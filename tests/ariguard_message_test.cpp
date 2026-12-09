#include "settings/sections/ariguard_message.h"

#include <QtCore/QFile>
#include <QtCore/QList>
#include <QtCore/QPair>
#include <QtCore/QStringList>
#include <QtCore/QSet>
#include <QtCore/QTextStream>

#include <iostream>

namespace {

using namespace Qt::StringLiterals;

const QList<QPair<QString, QString>> kSignalLabels = {
    { u"CREDENTIAL_REQUEST"_s, u"Request for a password, account token, recovery phrase, login code or card security code."_s },
    { u"GIVEAWAY_CLAIM"_s, u"Giveaway with a request to claim a prize."_s },
    { u"PAYMENT_REQUEST"_s, u"Request to pay an upfront fee."_s },
    { u"URGENCY"_s, u"Pressure to act urgently."_s },
    { u"EXECUTABLE_REQUEST"_s, u"Request to download or run an executable."_s },
    { u"QR_LOGIN"_s, u"Request to sign in using a QR code."_s },
    { u"REMOTE_ACCESS_REQUEST"_s, u"Request for remote access or use of remote-control software."_s },
};

bool CheckVector(const QStringList &fields) {
    const auto id = fields[0];
    const auto result = AriGuard::DescribeMessage(fields[3], false);
    const auto expectedLevel = fields[1];
    const auto high = result.startsWith(u"Serious risk indicators found."_s);
    const auto caution = result.startsWith(u"Risk indicators require attention."_s);
    const auto clear = result.startsWith(u"No known indicators found."_s);
    const auto actualLevel = high ? u"HIGH"_s : caution ? u"CAUTION"_s : clear ? u"NO_SIGNAL"_s : u"INVALID"_s;
    QSet<QString> expected;
    if (fields[2] != u"-"_s) {
        for (const auto &signal : fields[2].split(',')) expected.insert(signal);
    }
    QSet<QString> actual;
    for (const auto &[signal, label] : kSignalLabels) {
        if (result.contains(label)) actual.insert(signal);
    }
    if (actualLevel != expectedLevel || actual != expected) {
        std::cerr << "AriShield vector failed: " << id.toStdString()
                  << " expected " << expectedLevel.toStdString()
                  << " / " << expected.size() << " signals, got "
                  << actualLevel.toStdString() << " / " << actual.size() << " signals\n";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "Expected path to ARISHIELD_TEST_VECTORS.tsv\n";
        return 2;
    }
    QFile file(QString::fromLocal8Bit(argv[1]));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        std::cerr << "Could not open shared AriShield vectors\n";
        return 2;
    }
    QTextStream stream(&file);
    const auto header = stream.readLine();
    if (header != u"id\texpected_level\texpected_signals\ttext"_s) {
        std::cerr << "Invalid AriShield vector header\n";
        return 2;
    }
    int count = 0;
    while (!stream.atEnd()) {
        const auto line = stream.readLine();
        if (line.isEmpty() || line.startsWith(u"#"_s)) continue;
        const auto fields = line.split('\t', Qt::KeepEmptyParts);
        if (fields.size() != 4 || !CheckVector(fields)) return 1;
        ++count;
    }
    if (count < 15) {
        std::cerr << "Shared AriShield vector set is incomplete\n";
        return 1;
    }
    std::cout << count << " shared AriShield vectors passed\n";
    return 0;
}
