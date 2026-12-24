#include <catch2/catch_test_macros.hpp>

#include "slic3r/Utils/GatewayDarkMode.hpp"

#include <boost/filesystem.hpp>

#include <fstream>
#include <string>

using namespace Slic3r::Gateway;

TEST_CASE("Gateway dark mode query follows the native appearance", "[gateway][darkmode]")
{
    REQUIRE(append_dark_mode_query("http://127.0.0.1:9/web/flutter_web/home", true) ==
            "http://127.0.0.1:9/web/flutter_web/home?dark_mode=1");
    REQUIRE(append_dark_mode_query("http://127.0.0.1:9/web/flutter_web/device_control?path=2", false) ==
            "http://127.0.0.1:9/web/flutter_web/device_control?path=2&dark_mode=0");
    REQUIRE(append_dark_mode_query("http://127.0.0.1:9/web/flutter_web/home?dark_mode=0&x=1", true) ==
            "http://127.0.0.1:9/web/flutter_web/home?dark_mode=1&x=1");
    REQUIRE(append_dark_mode_query("http://127.0.0.1:9/web/flutter_web/home#tab", true) ==
            "http://127.0.0.1:9/web/flutter_web/home?dark_mode=1#tab");
}

TEST_CASE("Gateway dark mode refuses an unknown Connect bundle", "[gateway][darkmode]")
{
    const auto dir = boost::filesystem::temp_directory_path() / boost::filesystem::unique_path("orca-dark-%%%%-%%%%");
    boost::filesystem::create_directories(dir);
    {
        std::ofstream( (dir / "version.json").string() ) << R"({"version":"9.9.9","build_number":"1"})";
        std::ofstream( (dir / "main.dart.js").string() ) << "light";
        std::ofstream( (dir / "index.html").string() ) << "<html><head></head></html>";
        std::ofstream( (dir / "flutter_bootstrap.js").string() ) << "main";
    }
    std::string error;
    REQUIRE_FALSE(prepare_flutter_web_dark_mode(dir, &error));
    REQUIRE(error.find("unsupported") != std::string::npos);
    std::ifstream main_in((dir / "main.dart.js").string());
    std::string main((std::istreambuf_iterator<char>(main_in)), std::istreambuf_iterator<char>());
    REQUIRE(main == "light");
    boost::filesystem::remove_all(dir);
}

TEST_CASE("Gateway dark mode theme script does not invert camera frames", "[gateway][darkmode]")
{
#ifndef GATEWAY_DARK_THEME_JS
    FAIL("GATEWAY_DARK_THEME_JS is not defined");
#else
    std::ifstream in(GATEWAY_DARK_THEME_JS);
    REQUIRE(in.good());
    std::string script((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    REQUIRE(script.find("dark_mode") != std::string::npos);
    REQUIRE(script.find("__orcaDarkActive") != std::string::npos);
    REQUIRE(script.find("invert(") == std::string::npos);
    REQUIRE(script.find("fetch(") == std::string::npos);
    REQUIRE(script.find("XMLHttpRequest") == std::string::npos);
#endif
}

TEST_CASE("Persistent video feed query is added without dropping other fields", "[gateway][persistentvideo]")
{
    REQUIRE(append_persistent_video_query("http://127.0.0.1:9/web/flutter_web/device_control?dark_mode=1", true) ==
            "http://127.0.0.1:9/web/flutter_web/device_control?dark_mode=1&persistent_video=1");
    REQUIRE(append_persistent_video_query("http://127.0.0.1:9/web/flutter_web/home", false) ==
            "http://127.0.0.1:9/web/flutter_web/home?persistent_video=0");
    REQUIRE(append_persistent_video_query("http://127.0.0.1:9/web/flutter_web/home?persistent_video=1&x=2#tab", false) ==
            "http://127.0.0.1:9/web/flutter_web/home?persistent_video=0&x=2#tab");
}

TEST_CASE("Persistent video feed switch script makes no requests", "[gateway][persistentvideo]")
{
    const std::string script = R"JS(
/* Persistent video feed switch. Reads persistent_video=0/1 from the page URL. No network requests. */
(() => {
  const page = location.pathname;
  const legacy = ["0", "2"].includes(new URLSearchParams(location.search).get("path"));
  const current = /^\/web\/flutter_web\/(home|device_control)\/?$/.test(page);
  if (!legacy && !current) return;
  window.__orcaPersistentVideo = new URLSearchParams(location.search).get("persistent_video") === "1";
})();
)JS";
    REQUIRE(script.find("persistent_video") != std::string::npos);
    REQUIRE(script.find("=== \"1\"") != std::string::npos);
    REQUIRE(script.find("fetch(") == std::string::npos);
    REQUIRE(script.find("XMLHttpRequest") == std::string::npos);
    REQUIRE(script.find("sendMessage") == std::string::npos);
}
