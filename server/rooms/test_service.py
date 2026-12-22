# SPDX-License-Identifier: LicenseRef-MITNC-1.0
"""Use a temporary SQLite file or an explicitly selected disposable MySQL sl_test."""
import base64
import concurrent.futures
import json
import os
import secrets
import subprocess
import sys
import socket
import sqlite3
import tempfile
from pathlib import Path
from contextlib import closing
import time
from urllib import request, error

sqlite = os.environ.get('SL_DB_DRIVER', 'sqlite') == 'sqlite'
if sqlite:
    tmp = tempfile.TemporaryDirectory()
    db_file = str(Path(tmp.name) / 'rooms.db')
    os.environ['SL_SQLITE_PATH'] = db_file
    for name in ('SL_DB_USER', 'SL_DB_PASSWORD', 'SL_DB_NAME', 'SL_TEST_GUEST_PASSWORD'):
        os.environ.pop(name, None)
elif os.environ.get('SL_DB_DRIVER') != 'mysql' or os.environ.get('SL_DB_NAME') != 'sl_test':
    raise SystemExit('MySQL tests require a disposable sl_test database with schema.sql already loaded.')
with socket.socket() as reserve:
    reserve.bind(('127.0.0.1', 0))
    os.environ['SL_HTTP_PORT'] = str(reserve.getsockname()[1])
exe = sys.argv[1]
origin = 'http://127.0.0.1:' + os.environ['SL_HTTP_PORT']
opener = request.build_opener(request.ProxyHandler({}))
room = '%06d' % (100000 + secrets.randbelow(900000))

def key():
    return base64.b64encode(secrets.token_bytes(32)).decode()

owner = dict(owner=key(),gateway=key(),room=room)

def admin(action,**kw):
    cmd = {**owner,'op':action,**kw}
    run = subprocess.run([exe,'--admin'],input=json.dumps(cmd).encode(),stdout=subprocess.PIPE,
                         check=True,timeout=10)
    return json.loads(run.stdout)

def post(action,**kw):
    data = json.dumps(kw).encode()
    req = request.Request(origin+'/v1/'+action,data,{'Content-Type':'application/json'})
    try:
        with opener.open(req,timeout=8) as response:
            return json.load(response)
    except error.HTTPError as exc:
        return json.load(exc) if exc.code in (400,503) else exc.code

def apply(i):
    item = dict(ticket=secrets.token_hex(32),nickname='小队员 '+str(i),device=key(),room=room)
    assert post('join',**item)=={'state':'pending'}
    return item

def storage_checks():
    # The default must work without a MySQL service, even in a dual-driver build.
    env = os.environ.copy()
    env.pop('SL_DB_DRIVER', None)
    env.pop('SL_SQLITE_PATH', None)
    path = Path(tmp.name) / 'squadlink.db'

    def probe(**settings):
        result = subprocess.run([os.path.abspath(exe), '--admin'], input=b'{}', capture_output=True,
                                cwd=tmp.name, env={**env, **settings}, timeout=10)
        return result.returncode, json.loads(result.stdout)['error']

    assert probe(SL_DB_DRIVER='typo') == (1, 'configuration')
    assert probe(SL_DB_NAME='legacy') == (1, 'configuration')
    assert not path.exists()
    assert probe() == (0, 'invalid')
    assert path.exists()
    with closing(sqlite3.connect(path)) as db, db:
        assert db.execute('PRAGMA user_version').fetchone() == (1,)
        db.execute('PRAGMA user_version=99')
    assert probe() == (1, 'schema')
    with closing(sqlite3.connect(path)) as db:
        assert db.execute('PRAGMA user_version').fetchone() == (99,)


def run():
    for _ in range(80):
        if process.poll() is not None:
            raise RuntimeError('Room service exited during startup')
        try:
            if post('status',ticket='x')=={'error':'invalid'}: break
        except error.URLError:
            time.sleep(.1)
    else:
        raise RuntimeError('Room service did not become ready')
    created = admin('create',origin='https://room.example.org',title='周末小队')
    assert created.get('room')==room, created
    assert admin('list',owner=key())=={'error':'unregistered'}
    assert post('admin',op='list')==404
    assert post('join',room=room,nickname='Hi',device=key(),ticket='0')=={'error':'invalid'}
    assert post('status',ticket=secrets.token_hex(32))=={'error':'missing'}
    assert admin('close')['state']=='close'
    assert post('join',room=room,nickname='Hi',device=key(),ticket=secrets.token_hex(32))=={'error':'closed'}
    admin('open')
    x=apply('cancel')
    assert post('cancel',ticket=x['ticket'])['state']=='cancelled'
    a,b,c=apply(1),apply(2),apply(3)
    assert post('join',**dict(a,ticket=secrets.token_hex(32)))=={'error':'conflict'}
    people=admin('list')['people']
    assert [p['nickname'] for p in people]==[a['nickname'],b['nickname'],c['nickname']]
    assert 'ticket' not in json.dumps(people)
    def ref(i):
        return dict(id=people[i]['id'],device=people[i]['device'],slot=12)
    assert admin('reserve',**dict(ref(0),device=key()))['error']=='missing'
    assert admin('reject',**ref(2))['state']=='rejected'
    assert post('status',ticket=c['ticket'])['state']=='rejected'
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        result=list(pool.map(lambda i:admin('reserve',**ref(i)),[0,1]))
    won=result.index({'state':'adding'})
    assert result[1-won]=={'error':'conflict'}
    chosen = (a,b)[won]
    who = ref(won)
    assert admin('reserve',**who)['state']=='adding'
    assert post('status',ticket=chosen['ticket'])=={'state':'pending'}
    assert admin('publish',invite='bad',**who)['error']=='invalid'
    # A non-functional fixture, full signature verification runs in the Qt client tests.
    assert admin('publish',invite='PL1.fixture',**who)['state']=='approved'
    account = post('status', ticket=chosen['ticket'])
    assert account['state'] == 'approved' and account['invite'] == 'PL1.fixture'
    assert account['user_id'] and len(account['recovery']) == 64
    assert post('status', ticket=chosen['ticket']) == account
    new_device = key()
    def switch(code, **kw):
        candidate = dict(room=room, ticket=secrets.token_hex(32), device=new_device, recovery=code)
        candidate.update(kw)
        return post('join', **candidate), candidate['ticket']
    def pending_change():
        entry = next(p for p in admin('list')['people'] if p['device'] == new_device)
        assert entry['nickname'] == chosen['nickname'] and entry['previous'] == chosen['device']
        assert entry['slot'] == 12 and entry['user_id'] == account['user_id']
        return dict(id=entry['id'], device=new_device, slot=12, previous=entry['previous'])
    assert switch(secrets.token_hex(32))[0] == {'error':'recovery'}
    assert switch(account['recovery'], device=chosen['device'])[0] == {'error':'conflict'}
    ok, cancelled = switch(account['recovery'])
    assert ok == {'state':'pending'}
    assert post('cancel',ticket=cancelled) == {'state':'cancelled'}
    ok, denied = switch(account['recovery'])
    assert ok == {'state':'pending'}
    assert admin('reject', **pending_change()) == {'state':'rejected'}
    assert post('status', ticket=denied) == {'state':'rejected'}
    assert post('status', ticket=chosen['ticket']) == account
    ok, ticket = switch(account['recovery'])
    assert ok == {'state':'pending'}
    assert switch(account['recovery'], device=key())[0] == {'error':'conflict'}
    change = pending_change()
    assert admin('reserve', **dict(change, slot=13)) == {'error':'conflict'}
    assert admin('reserve', **dict(change, previous=key())) == {'error':'conflict'}
    assert admin('reserve', **change) == {'state':'adding'}
    assert admin('sync_failed', **change) == {'state':'adding'}
    assert admin('logs')['logs'][0]['result'] == 'retry'
    assert admin('revoke', **who) == {'error':'conflict'}
    assert post('status', ticket=ticket) == {'state':'pending'}
    assert admin('reserve', **change) == {'state':'adding'}
    assert admin('publish', invite='PL1.second', **change) == {'state':'approved'}
    restored = post('status', ticket=ticket)
    assert restored['user_id'] == account['user_id'] and restored['invite'] == 'PL1.second'
    assert restored['recovery'] != account['recovery']
    assert post('status',ticket=chosen['ticket']) == {'state':'removed'}
    assert switch(account['recovery'], device=key())[0] == {'error':'recovery'}
    logs = admin('logs')['logs']
    assert {'create', 'join', 'rebind', 'reserve', 'publish', 'cancel', 'reject'} <= {e['action'] for e in logs}
    for secret in (ticket, account['recovery'], restored['recovery'], 'PL1.', new_device):
        assert secret not in json.dumps(logs)
    who = dict(id=change['id'], device=new_device, slot=12)
    chosen = dict(ticket=ticket)
    queued, pending_ticket = switch(restored['recovery'], device=key())
    assert queued == {'state':'pending'}
    assert admin('revoke',**who)['state']=='removing'
    assert post('status', ticket=pending_ticket) == {'state':'rejected'}
    assert switch(restored['recovery'], device=key())[0] == {'error':'recovery'}
    assert 'invite' not in post('status',ticket=chosen['ticket'])
    assert admin('release',**who)['state']=='removed'
    assert post('status',ticket=chosen['ticket'])=={'state':'removed'}
    assert admin('reserve',**ref(1-won))['state']=='adding'
    # A replacement consumes no new slot, even when the room has filled up.
    assert admin('publish', invite='PL1.spacer', **ref(1-won)) == {'state':'approved'}
    member = post('status', ticket=(a,b)[1-won]['ticket'])
    for slot in range(13,18):
        guest=apply(slot)
        pending=next(p for p in admin('list')['people'] if p['device']==guest['device'])
        assert admin('reserve',id=pending['id'],device=guest['device'],slot=slot)['state']=='adding'
    assert post('join',room=room,nickname='第七名好友',device=key(),ticket=secrets.token_hex(32))=={'error':'full'}
    accepted, at_capacity = switch(member['recovery'], device=key())
    assert accepted == {'state':'pending'}
    assert post('cancel', ticket=at_capacity) == {'state':'cancelled'}
    assert admin('logs', owner=key()) == {'error':'unregistered'}
    assert admin('create', gateway=key(), owner=key(), origin='https://test.example.org',
                 title='冲突小队') == {'error':'conflict'}
    if sqlite:
        with closing(sqlite3.connect(db_file)) as db, db:
            assert db.execute('SELECT COUNT(*) FROM sl_users').fetchone()[0] == 8
            db.execute("UPDATE sl_requests SET expires_at=0 WHERE state='approved'")
        assert post('status', ticket=(a,b)[1-won]['ticket']) == {'state':'expired'}
        admin('list')
        with closing(sqlite3.connect(db_file)) as db, db:
            assert db.execute('SELECT COUNT(*) FROM sl_requests WHERE invitation IS NOT NULL').fetchone()[0] == 0
            assert {row[0] for row in db.execute("SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'")} == {
                'sl_users', 'sl_teams', 'sl_team_members', 'sl_requests', 'sl_logs'}
            assert not list(db.execute('PRAGMA foreign_key_check'))
            snapshot = '\n'.join(db.iterdump())
            assert all(secret not in snapshot for secret in (ticket, account['recovery'], restored['recovery']))
    print('PASS: account, recovery, rotation, audit, join, isolation, close/open, rejection, cancellation, duplicate, concurrent slot, retry, delivery, revoke, capacity')

if sqlite:
    storage_checks()
http_env=os.environ.copy()
if 'SL_TEST_GUEST_PASSWORD' in http_env:
    http_env.update(SL_DB_USER='sl_guest',SL_DB_PASSWORD=http_env.pop('SL_TEST_GUEST_PASSWORD'))
process=subprocess.Popen([exe],env=http_env)
try:
    run()
    if len(sys.argv) > 2:
        env=dict(os.environ,SL_TEST_ROOMS_EXE=os.path.abspath(exe),QT_QPA_PLATFORM='offscreen')
        subprocess.run([sys.argv[2],'roomIntegration'],env=env,check=True,timeout=45)
finally:
    process.terminate()
    process.wait(timeout=10)
    if sqlite:
        tmp.cleanup()
