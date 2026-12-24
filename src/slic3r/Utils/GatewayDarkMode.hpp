#pragma once

#include <boost/filesystem/path.hpp>

#include <string>

namespace Slic3r { namespace Gateway {

// Adds or replaces dark_mode=0/1 on a gateway page URL. Other query fields and the fragment stay.
std::string append_dark_mode_query(std::string url, bool dark);

// Patches a known Connect flutter_web bundle so Home and Device can follow dark_mode.
// Unknown or already-patched bundles are left unchanged. Returns true when the bundle is
// patched or was already patched for a known build.
// Same as prepare_flutter_web_patches. Kept for existing callers.
bool prepare_flutter_web_dark_mode(const boost::filesystem::path& flutter_web_dir, std::string* error = nullptr);

// Adds persistent_video=0/1 to a gateway page URL. Other query fields and the fragment stay.
std::string append_persistent_video_query(std::string url, bool persistent);

}} // namespace Slic3r::Gateway
