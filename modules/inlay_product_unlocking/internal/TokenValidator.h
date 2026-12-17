#pragma once

#include "../Unlocker.h"

#include <limits>
#include <optional>

#include <juce_core/juce_core.h>

namespace inlay::internal {
    class UnlockerTests;

    inline constexpr int maxRefreshDelayMs = 10000;

    struct AccessToken {
        static constexpr juce::int64 millisecondsPerDay = 24LL * 3600 * 1000;

        juce::String productId;
        juce::String deviceId;
        juce::String userEmail;
        juce::String licenseID;
        LicenseType licenseType = LicenseType::undefined;
        std::optional<juce::Time> licenseExpiresAt;
        juce::Time issuedAt;
        juce::Time expiresAt;
        juce::int64 refreshIntervalDays = 1;

        bool hasSameGrantAs(const AccessToken& other) const {
            return issuedAt == other.issuedAt && expiresAt == other.expiresAt
                && refreshIntervalDays == other.refreshIntervalDays && userEmail == other.userEmail
                && licenseID == other.licenseID && licenseType == other.licenseType
                && licenseExpiresAt == other.licenseExpiresAt;
        }

        juce::Time getRefreshUntil() const {
            if (refreshIntervalDays == -1)
                return {};

            const auto issuedMs = issuedAt.toMilliseconds();
            constexpr auto maxMs = std::numeric_limits<juce::int64>::max();
            if (issuedMs > maxMs - maxRefreshDelayMs
                || refreshIntervalDays > (maxMs - maxRefreshDelayMs - issuedMs) / millisecondsPerDay)
                return juce::Time(maxMs);

            return juce::Time(issuedMs + refreshIntervalDays * millisecondsPerDay + maxRefreshDelayMs);
        }

        bool shouldRefresh() const {
            if (refreshIntervalDays == -1)
                return false;

            if (refreshIntervalDays > std::numeric_limits<juce::int64>::max() / millisecondsPerDay)
                return false;

            return juce::Time::currentTimeMillis() - issuedAt.toMilliseconds() > refreshIntervalDays * millisecondsPerDay;
        }
    };

    class TokenValidator {
    public:
        TokenValidator(const juce::String &productIdToUse,
                       const juce::String &publicKeyToUse,
                       const juce::String &deviceIdToUse);

        std::optional<AccessToken> validateAccessToken(const juce::String &token, bool *clockSkew = nullptr) const;

    private:
        friend class UnlockerTests;

        std::optional<AccessToken> makeAccessTokenFromJSON(const juce::String &claimsJson) const;

        bool validateAccessTokenClaims(const AccessToken &token, bool *clockSkew = nullptr) const;

        const juce::String _productId;
        const juce::String _publicKey;
        const juce::String _deviceId;
    };
} // namespace inlay::internal
