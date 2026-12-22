// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include <QByteArray>
#include <QString>
#include <array>
#include <cstdint>

// Module lifetime matches the application. All adapter operations run on one worker.
class Native final {
public:
    bool load(QString& why);
    bool ready() const { return loaded; }
    QByteArray newKey() const;
    QByteArray publicCode(const QByteArray& key) const;
    bool sign(const QByteArray& seed, const QByteArray& msg, QByteArray& id, QByteArray& sig) const;
    bool verify(const QByteArray& id, const QByteArray& msg, const QByteArray& sig) const;
#ifdef _WIN32
    unsigned long start(const QByteArray& key, const QByteArray& server,
                        const std::array<unsigned char, 4>& ip, unsigned short port, unsigned char number,
                        const QByteArray& targets) const;
    unsigned long handshake(unsigned long long& last) const;
    void stop() const;
#endif

private:
    bool loaded = false;
#ifdef _WIN32
    using B = unsigned char;
    using D = unsigned long;
    int (*generate)(B*) = nullptr;
    int (*derive)(const B*, B*) = nullptr;
    int (*signMsg)(const B*, const B*, D, B*, B*) = nullptr;
    int (*verifyMsg)(const B*, const B*, D, const B*) = nullptr;
    D (*openLink)(const B*, const B*, const B*, unsigned short, B, const B*, unsigned) = nullptr;
    D (*getHandshake)(unsigned long long*) = nullptr;
    void (*closeLink)() = nullptr;
#endif
};

void wipe(QByteArray& data);
