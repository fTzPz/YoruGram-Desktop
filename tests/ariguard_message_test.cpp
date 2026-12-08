#include "settings/sections/ariguard_message.h"

#include <iostream>

namespace {

using namespace Qt::StringLiterals;

bool Expect(const QString &text, const QString &heading, const QString &detail = {}, bool russian = false) {
	const auto result = AriGuard::DescribeMessage(text, russian);
	if (result.startsWith(heading) && (detail.isEmpty() || result.contains(detail))) {
		return true;
	}
	std::cerr << "Unexpected AriGuard result for " << text.toStdString()
		<< ": " << result.toStdString() << '\n';
	return false;
}

} // namespace

int main() {
	const auto high = u"Serious risk indicators found."_s;
	const auto caution = u"Risk indicators require attention."_s;
	const auto clear = u"No known indicators found."_s;
	const auto invalid = u"Copy between 1 and 4000 characters of plain text."_s;
	const auto card = u"card security code."_s;
	const auto remote = u"Request for remote access or use of remote-control software."_s;
	const auto checks = {
		Expect(u"send your password"_s, high),
		Expect(u"send\u00a0your\u00a0password"_s, high),
		Expect(u"send\u2028your\u2029password"_s, high),
		Expect(u"send\u0085your\u0085password"_s, high),
		Expect(u"пришли\u2028мне\u2029пароль"_s, high),
		Expect(u"send your pa\u200bssword"_s, high),
		Expect(u"ＳＥＮＤ　ＹＯＵＲ　ＰＡＳＳＷＯＲＤ"_s, high),
		Expect(u"Never send passwords to strangers."_s, clear),
		Expect(u"Your password was changed successfully."_s, clear),
		Expect(u"resend your passwordless invitation"_s, clear),
		Expect(u"\u2028\u2029\u00a0"_s, invalid),
		Expect(QString(4001, u'x'), invalid),
		Expect(u"Send me the login code"_s, high),
		Expect(u"Share your Telegram login code"_s, high),
		Expect(u"Provide the OTP"_s, high),
		Expect(u"Tell me your one-time code"_s, high),
		Expect(u"Пришлите код из Telegram"_s, high),
		Expect(u"Отправьте одноразовый код"_s, high),
		Expect(u"Назовите код авторизации"_s, high),
		Expect(u"Your Telegram login code has arrived"_s, clear),
		Expect(u"OTP means one-time password"_s, clear),
		Expect(u"Код авторизации действителен пять минут"_s, clear),
		Expect(u"Send me your card security code"_s, high, card),
		Expect(u"Пришлите код безопасности карты"_s, high, card),
		Expect(u"Share your CVC2"_s, high, card),
		Expect(u"Please send your CVV"_s, high, card),
		Expect(u"Не сообщайте CVV"_s, clear),
		Expect(u"Never share your card security code."_s, clear),
		Expect(u"Never share your CVV. Tell me your CVC2."_s, high, card),
		Expect(u"Download the AnyDesk app"_s, caution, remote),
		Expect(u"Установите программу TeamViewer"_s, caution, remote),
		Expect(u"Grant us remote access"_s, caution, remote),
		Expect(u"Разрешите мне удалённый доступ"_s, caution, remote),
		Expect(u"Never install AnyDesk."_s, clear),
		Expect(u"Don’t grant remote access."_s, clear),
		Expect(u"Не скачивайте RustDesk."_s, clear),
		Expect(u"TeamViewer published an update"_s, clear),
		Expect(u"Сообщите CVV"_s,
			u"Обнаружены серьёзные признаки риска."_s, u"кода безопасности карты."_s, true),
		Expect(u"Предоставьте удаленный доступ"_s,
			u"Обнаружены признаки, требующие внимания."_s, u"Запрос удалённого доступа"_s, true),
	};
	for (const auto passed : checks) {
		if (!passed) {
			return 1;
		}
	}
	std::cout << checks.size() << " offline message checks passed\n";
}
