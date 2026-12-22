// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Model.h"
#include <QObject>
#include <QThread>
#include <QTimer>

#include "LinkStatus.h"

class Adapter {
public:
    virtual ~Adapter() = default;
    virtual unsigned long start(const Invite&, bool relay) = 0;
    virtual unsigned long query(unsigned long long& filetime) = 0;
    virtual void stop() = 0;
};

class Driver final : public Adapter {
    const Profile& profile;

public:
    explicit Driver(const Profile& p) : profile(p) {}
    unsigned long start(const Invite&, bool) override;
    unsigned long query(unsigned long long& filetime) override { return profile.api.handshake(filetime); }
    void stop() override { profile.api.stop(); }
};

// Monotonic seconds govern timeouts and backoff. Only handshake age uses wall time.
class Connection {
    Adapter& adapter;
    Status current;
    Invite invite;
    bool relay = false, opened = false;
    int retries = 0;
    qint64 due = 0;
    void attempt(qint64 now);
    void release();
    void lost(QString why, qint64 now);

public:
    explicit Connection(Adapter& a) : adapter(a) {}
    ~Connection() { release(); }
    void begin(const Invite&, bool relay, qint64 now);
    void tick(qint64 now, qint64 epoch);
    void cancel();
    Status status() const { return current; }
};

class Worker final : public QObject {
    Q_OBJECT
    Driver driver;
    Connection link;
    QTimer* timer;
    void publish();

public:
    explicit Worker(const Profile&);
    void begin(const Invite&, bool);
    void stop();
signals:
    void changed(int stage, QString text);
};

class LinkService final : public QObject {
    Q_OBJECT
    QThread thread;
    Worker* worker;
    unsigned long long generation = 0;
    QMetaObject::Connection subscription;

public:
    explicit LinkService(const Profile&);
    ~LinkService() override;
    void begin(const Invite&, bool);
    void stop();
signals:
    void changed(int stage, QString text);
};
