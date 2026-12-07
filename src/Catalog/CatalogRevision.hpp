#pragma once

#include <algorithm>
#include <string_view>

namespace catgirl::engine {
inline constexpr std::string_view PreviousCatalogRef = "sha256:0e8faedfe1d6f5a5ac3aba7440940c8c35e4b55cb320d720a81d0a4e12cc8bcf";
inline constexpr std::string_view Studio251CatalogRef = "sha256:06d7d284938c7115796d4ff76045318b692bd0d4c303eadba8e32e99430a667e";
inline constexpr std::string_view Historical252CatalogRef = "sha256:e88208bc86440b2305c102bbbc92f6ba26e3d421c130e3e8295b9877e9d51fdb";
inline constexpr std::string_view Current252CatalogRef = "sha256:a910cbc66238b0e4b7bda8e8320a3f7bd7a78934edbba78e98dc6f7d50b44d1c";

inline bool IsDigest(std::string_view digest) {
    return digest.size() == 64 && std::ranges::all_of(digest, [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

inline std::string_view LegacyComposition(std::string_view format) {
    if (format == "landscape" || format == "wide" || format == "fhd") return "wallpaper-right";
    if (format == "vertical") return "wallpaper-vertical";
    if (format == "mascot") return "mascot";
    return "free";
}

enum class CatalogRebase { None, IdentityOnly, LegacyComposition };

inline CatalogRebase RebaseBetween(std::string_view from, std::string_view to) {
    if ((from == PreviousCatalogRef && to == Studio251CatalogRef) ||
        (from == Historical252CatalogRef && to == Current252CatalogRef))
        return CatalogRebase::IdentityOnly;
    if ((from == PreviousCatalogRef || from == Studio251CatalogRef) &&
        (to == Historical252CatalogRef || to == Current252CatalogRef))
        return CatalogRebase::LegacyComposition;
    return CatalogRebase::None;
}
}  // namespace catgirl::engine
