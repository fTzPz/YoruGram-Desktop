#include "settings/sections/arimoderation.h"

#include <iostream>

namespace {

using AriModeration::Status;
using namespace Qt::StringLiterals;

bool Expect(
	const QString &text,
	const QString &rules,
	bool checkInvites,
	Status status,
	bool hasInvite = false,
	const QStringList &matches = {}) {
	const auto result = AriModeration::Inspect(text, rules, checkInvites);
	if (result.status == status
		&& result.hasInvite == hasInvite
		&& result.matches == matches) {
		return true;
	}
	std::cerr << "Unexpected moderation result for: " << text.toStdString() << '\n';
	return false;
}

} // namespace

int main() {
	const auto checks = {
		Expect(u"РЕКЛАМА и Спам"_s, u"  спам\r\nреклама\nРЕКЛАМА\r  спам\n"_s, false,
			Status::Checked, false, { u"спам"_s, u"реклама"_s }),
		Expect(u"CAFE\u0301"_s, u"café"_s, false, Status::Checked, false, { u"café"_s }),
		Expect(u"breakfast"_s, u"FAST"_s, false, Status::Checked, false, { u"fast"_s }),
		Expect(u"обычное сообщение"_s, u"реклама"_s, false, Status::Checked),
		Expect(u"https://t.me/+token_1"_s, {}, true, Status::Checked, true),
		Expect(u"(t.me/+token_1)"_s, {}, true, Status::Checked, true),
		Expect(u"[HTTPS://Telegram.Me/JOINCHAT/Ab-c_0]"_s, {}, true, Status::Checked, true),
		Expect(u"join\u00a0tg://join?invite=token"_s, {}, true, Status::Checked, true),
		Expect(u"\"https://t.me/+token\""_s, {}, true, Status::Checked, true),
		Expect(u"'t.me/+token'"_s, {}, true, Status::Checked, true),
		Expect(u"«https://t.me/+token»"_s, {}, true, Status::Checked, true),
		Expect(u"“telegram.me/joinchat/token”"_s, {}, true, Status::Checked, true),
		Expect(u"‘tg://join?invite=token’"_s, {}, true, Status::Checked, true),
		Expect(u"{t.me/+token}"_s, {}, true, Status::Checked, true),
		Expect(u"<https://t.me/+token>"_s, {}, true, Status::Checked, true),
		Expect(u"https://t.me/channel"_s, {}, true, Status::Checked),
		Expect(u"evilt.me/+token"_s, {}, true, Status::Checked),
		Expect(u"sub.t.me/+token"_s, {}, true, Status::Checked),
		Expect(u"user@t.me/+token"_s, {}, true, Status::Checked),
		Expect(u"https://not-t.me/+token"_s, {}, true, Status::Checked),
		Expect(u"https://t.me.example/+token"_s, {}, true, Status::Checked),
		Expect(u"https://example.com/t.me/+token"_s, {}, true, Status::Checked),
		Expect(u"https://t.me/+"_s, {}, true, Status::Checked),
		Expect(u"https://t.me/+token"_s, u"token"_s, false, Status::Checked, false, { u"token"_s }),
		Expect(u"text"_s, u"\n\u00a0\n"_s, false, Status::NoRules),
		Expect(u"\u00a0 \n"_s, u"rule"_s, true, Status::InvalidText),
		Expect(QString(4001, u'x'), u"x"_s, false, Status::InvalidText),
		Expect(u"x"_s, QString(1001, u'x'), true, Status::InvalidRules),
		Expect(QString(4000, u'x'), QString(1000, u'x'), false,
			Status::Checked, false, { QString(1000, u'x') }),
	};
	for (const auto passed : checks) {
		if (!passed) {
			return 1;
		}
	}
	std::cout << checks.size() << " offline moderation checks passed\n";
}
