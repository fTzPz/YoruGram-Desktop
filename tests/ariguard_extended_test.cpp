#include "settings/sections/ariguard_message.h"

#include <iostream>

namespace {

using namespace Qt::StringLiterals;

bool Expect(const QString &text, const QString &heading) {
	const auto result = AriGuard::DescribeMessage(text, false);
	if (result.startsWith(heading)) {
		return true;
	}
	std::cerr << "Unexpected AriGuard result for: " << text.toStdString() << '\n';
	return false;
}

} // namespace

int main() {
	const auto high = u"Serious risk indicators found."_s;
	const auto clear = u"No known indicators found."_s;
	const auto invalid = u"Copy between 1 and 4000 characters of plain text."_s;
	const auto checks = {
		Expect(u"send your password"_s, high),
        Expect(u"Я солью твой адрес"_s, high),
        Expect(u"Pay me or I will publish the photos"_s, high),
        Expect(u"Please update your address"_s, clear),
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
		Expect(u"Paste your verification code"_s, high),
		Expect(u"Forward the login code"_s, high),
		Expect(u"Read out your OTP"_s, high),
		Expect(u"Перешли код из уведомления"_s, high),
		Expect(u"Продиктуйте код для входа"_s, high),
		Expect(u"Вставьте одноразовый код"_s, high),
		Expect(u"Перешлите код из Telegram"_s, high),
		Expect(u"Продиктуй код из смс"_s, high),
		Expect(u"Forward the meeting notes"_s, clear),
		Expect(u"Вставьте ссылку на документ"_s, clear),
		Expect(u"Код для входа уже отправлен"_s, clear),
	};
	for (const auto passed : checks) {
		if (!passed) {
			return 1;
		}
	}
	std::cout << checks.size() << " offline message checks passed\n";
}
