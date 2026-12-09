#include "settings/sections/arishield_status.h"

#include <QtCore/QStringList>

#include <iostream>

using namespace Qt::StringLiterals;

int main() {
    const auto english = AriShield::DescribeDashboard(false);
    const auto russian = AriShield::DescribeDashboard(true);
    const QStringList englishRequired = {
        u"ACTIVE"_s, u"PARTIAL"_s, u"PLANNED"_s, u"Message analysis"_s,
        u"Link structure inspection"_s, u"QR decoding"_s, u"Image OCR"_s,
        u"APK/EXE"_s, u"WAF and DDoS protection"_s,
        u"No warning does not prove"_s,
    };
    const QStringList russianRequired = {
        u"АКТИВНО"_s, u"ЧАСТИЧНО"_s, u"ЗАПЛАНИРОВАНО"_s,
        u"Анализ сообщений"_s, u"Проверка структуры ссылок"_s,
        u"QR-декодирование"_s, u"OCR изображений"_s, u"APK/EXE"_s,
        u"WAF и DDoS-защита"_s, u"не доказывает безопасность"_s,
    };
    for (const auto &value : englishRequired) {
        if (!english.contains(value)) {
            std::cerr << "AriShield English dashboard is missing a required status\n";
            return 1;
        }
    }
    for (const auto &value : russianRequired) {
        if (!russian.contains(value)) {
            std::cerr << "AriShield Russian dashboard is missing a required status\n";
            return 1;
        }
    }
    std::cout << "AriShield dashboard status contract passed in RU/EN\n";
    return 0;
}
