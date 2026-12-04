#pragma once

#include "NcmRequest.h"
#include <QStringList>

namespace ncm {
inline bool needsTlsRetry(const NcmRequest& request, int exitCode, int httpStatus)
{
    constexpr int tlsHandshakeError = 35;
    return request.url.scheme() == QStringLiteral("https")
        && exitCode == tlsHandshakeError && httpStatus == 0;
}

inline const QStringList& tls12Options()
{
    static const QStringList options{QStringLiteral("--tlsv1.2"), QStringLiteral("--tls-max"), QStringLiteral("1.2")};
    return options;
}
} // namespace ncm
