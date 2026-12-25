#pragma once

#include <QString>

namespace fusion::guest {

// The secret part of a remote guest input's link: 16 random bytes, base64url (22
// characters). Whoever has the link can join as that input's guest.
[[nodiscard]] QString makeGuestToken();
[[nodiscard]] bool isGuestToken(const QString& token);

// https://host:port/guest/<token> (an IPv6 host in brackets).
[[nodiscard]] QString guestLink(const QString& host, int port, const QString& token);

// The link with its token cut short, for logs ("https://…/guest/AbC…").
[[nodiscard]] QString guestTokenForLog(const QString& token);

} // namespace fusion::guest
