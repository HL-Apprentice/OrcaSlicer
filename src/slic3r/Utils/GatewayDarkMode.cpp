#include "GatewayDarkMode.hpp"

#include <boost/filesystem/fstream.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/log/trivial.hpp>
#include <openssl/sha.h>

#include <cctype>
#include <fstream>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace Slic3r { namespace Gateway {
namespace {

constexpr const char* kMarker = ".orca-gateway-dark.json";

struct BuildSpec
{
    const char* version;
    const char* build;
    const char* main_sha;
    const char* index_sha;
    const char* bootstrap_sha;
    const char* light;
    const char* dark;
    const char* background;
    const char* background_name;
    const char* scheme_prefix;
    const char* scheme_keys[3];
    const char* icon_ctor; // contains {name}
    const char* svg_helper;
    const char* svg_return;
    const char* image_helper;
    const char* button;
    const char* panel_hook;
    bool        full_scopes;
    const char* blend_from;
    const char* blend_to;
    const char* color_blend;
};

const BuildSpec kBuilds[] = {
    {"1.10.7", "20261207183104",
     "4496ea0e61bbabe6422aaa9565c45d59c3ce91371b41b4318ca5213c8d0bee28",
     "77b4d37d2fe3862a6633039e5c74aadd86dd14cd1e533e3e5c4fc94dfe2cb3b6",
     "dfacffc862a731af300c366d877aba2f9703f0eebbfa190ff8704b0bb0b9f9ad",
     "bwm", "bwn",
     "B.vA=new A.G(1,0.13725490196078433,0.1568627450980392,0.17647058823529413,B.h)", "B.vA",
     "B.apK=new A.tO(", {"B.mc", "B.me", "B.Ev"},
     "new A.f0(\"assets/svgs/{name}.svg\",20,20,B.B,null,",
     "by(a,b,c,d,e,f,g,h,i,j,k){", "return new A.f0",
     "m8(a,b,c,d,e,f,g,h,i,j,k){var s=null",
     "A.c_u(8,r.ax.c,40,B.ao6", "s=i?B.n:B.vF", true,
     "this.aC=new A.j2(s,B.dd,null,B.dE)",
     "this.aC=new A.j2(s,window.__orcaDarkActive&&s.__snorcaPlaceholder?B.a7l:B.dd,null,B.dE)",
     "h"},
    {"1.11.4", "20261222150925",
     "a7bc5c5aea1aca7ae4f9ed410ec65e9e7d47f080c53c7b344d6492daeb66d2dc",
     "77b4d37d2fe3862a6633039e5c74aadd86dd14cd1e533e3e5c4fc94dfe2cb3b6",
     "dfacffc862a731af300c366d877aba2f9703f0eebbfa190ff8704b0bb0b9f9ad",
     "bxC", "bxD",
     "B.vL=new A.G(1,0.13725490196078433,0.1568627450980392,0.17647058823529413,B.i)", "B.vL",
     "B.aqy=new A.tZ(", {"B.me", "B.mg", "B.EQ"},
     "new A.eV(\"assets/svgs/{name}.svg\",20,20,B.C,null,",
     "bz(a,b,c,d,e,f,g,h,i,j,k){", "return new A.eV",
     "mc(a,b,c,d,e,f,g,h,i,j,k){var s=null",
     "A.c10(8,r.ax.c,40,B.aoU", "s=i?B.n:B.vQ", false,
     nullptr, nullptr, "i"},
};

std::string read_file(const boost::filesystem::path& path)
{
    boost::filesystem::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("cannot read " + path.string());
    return std::string{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

void write_file(const boost::filesystem::path& path, const std::string& data)
{
    boost::filesystem::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        throw std::runtime_error("cannot write " + path.string());
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!out)
        throw std::runtime_error("cannot finish write " + path.string());
}

std::string sha256_hex(const std::string& data)
{
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(data.data()), data.size(), digest);
    static const char* hex = "0123456789abcdef";
    std::string out(SHA256_DIGEST_LENGTH * 2, '0');
    for (int i = 0; i < SHA256_DIGEST_LENGTH; ++i) {
        out[static_cast<size_t>(i) * 2]     = hex[digest[i] >> 4];
        out[static_cast<size_t>(i) * 2 + 1] = hex[digest[i] & 0x0f];
    }
    return out;
}

std::string color(const BuildSpec& spec, int r, int g, int b)
{
    return std::string("new A.G(1,") + std::to_string(r) + "/255," + std::to_string(g) + "/255," +
           std::to_string(b) + "/255,B." + spec.color_blend + ")";
}

std::string dark(const std::string& normal, const std::string& value)
{
    return "(window.__orcaDarkActive?" + value + ":" + normal + ")";
}

size_t count_of(const std::string& text, const std::string& needle)
{
    size_t count = 0;
    for (size_t pos = 0; (pos = text.find(needle, pos)) != std::string::npos; pos += needle.size())
        ++count;
    return count;
}

std::string replace_once(std::string text, const std::string& from, const std::string& to, const char* label)
{
    if (count_of(text, from) != 1)
        throw std::runtime_error(std::string(label) + " hook changed");
    const auto pos = text.find(from);
    text.replace(pos, from.size(), to);
    return text;
}

std::string replace_in_scope(std::string text, const char* scope, const std::string& from, const std::string& to, size_t expected, const char* label)
{
    const std::string start_token = std::string("A.") + scope + ".prototype={";
    const auto start = text.find(start_token);
    if (start == std::string::npos)
        throw std::runtime_error(std::string(label) + " scope missing");
    auto end = text.find("\nA.", start + 1);
    if (end == std::string::npos)
        end = text.size();
    std::string part = text.substr(start, end - start);
    if (count_of(part, from) != expected)
        throw std::runtime_error(std::string(label) + " hook changed");
    size_t pos = 0;
    while ((pos = part.find(from, pos)) != std::string::npos) {
        part.replace(pos, from.size(), to);
        pos += to.size();
    }
    return text.substr(0, start) + part + text.substr(end);
}

std::string json_string_field(const std::string& json, const char* key)
{
    const std::string token = std::string("\"") + key + "\"";
    auto pos = json.find(token);
    if (pos == std::string::npos)
        return {};
    pos = json.find(':', pos + token.size());
    if (pos == std::string::npos)
        return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos)
        return {};
    const auto end = json.find('"', pos + 1);
    if (end == std::string::npos)
        return {};
    return json.substr(pos + 1, end - pos - 1);
}

const BuildSpec* find_build(const std::string& version_json)
{
    const std::string version = json_string_field(version_json, "version");
    const std::string build   = json_string_field(version_json, "build_number");
    for (const BuildSpec& spec : kBuilds) {
        if (version == spec.version && build == spec.build)
            return &spec;
    }
    return nullptr;
}

std::string patch_main(std::string main, const BuildSpec& spec)
{
    const std::string panel   = color(spec, 62, 62, 69);
    const std::string surface = color(spec, 45, 45, 49);
    const std::string icon    = color(spec, 220, 220, 224);

    main = replace_once(main,
                        std::string("o,n,B.") + spec.light + ",m,l,k.d",
                        std::string("o,n,") + dark(std::string("B.") + spec.light, std::string("B.") + spec.dark) + ",m,l,k.d",
                        "theme mode");

    const std::string background_value = std::string(spec.background).substr(std::string(spec.background_name).size() + 1);
    main = replace_once(main, spec.background, std::string(spec.background_name) + "=" + dark(background_value, surface), "background");

    const auto scheme_start = main.find(spec.scheme_prefix);
    if (scheme_start == std::string::npos)
        throw std::runtime_error("color scheme missing");
    const auto scheme_end = main.find(')', scheme_start);
    if (scheme_end == std::string::npos)
        throw std::runtime_error("color scheme truncated");
    std::string scheme = main.substr(scheme_start, scheme_end - scheme_start + 1);
    std::string patched_scheme = scheme;
    const int rgb[3][3] = {{239, 239, 240}, {190, 190, 198}, {174, 174, 184}};
    for (int i = 0; i < 3; ++i) {
        const std::string key = spec.scheme_keys[i];
        const std::string repl = dark(key, color(spec, rgb[i][0], rgb[i][1], rgb[i][2]));
        size_t pos = 0;
        bool any = false;
        while ((pos = patched_scheme.find(key, pos)) != std::string::npos) {
            patched_scheme.replace(pos, key.size(), repl);
            pos += repl.size();
            any = true;
        }
        if (!any)
            throw std::runtime_error("color scheme token missing");
    }
    main = replace_once(main, scheme, patched_scheme, "color scheme");

    if (spec.full_scopes) {
        main = replace_in_scope(main, "SC", "A.p(a).ax.c", dark("A.p(a).ax.c", panel), 2, "device chrome");
        main = replace_once(main, "new A.ar(B.p_,", "new A.ar(" + dark("B.p_", panel) + ",", "printer popup");
        main = replace_in_scope(main, "LS", "A.p(a).ok.Q",
                                dark("A.p(a).ok.Q", "A.p(a).ok.Q.ea(" + color(spec, 190, 190, 198) + ",12,B.C)"), 1, "home label");
        main = replace_in_scope(main, "a5v", "A.p(a).ax.b", dark("A.p(a).ax.b", color(spec, 128, 191, 255)), 3, "home accent");
        main = replace_in_scope(main, "arZ", "B.dX", dark("B.dX", color(spec, 239, 239, 240)), 1, "header text");
        main = replace_in_scope(main, "arZ", "new A.ar(s.x,", "new A.ar(" + dark("s.x", color(spec, 54, 54, 60)) + ",", 1, "header fill");
        main = replace_in_scope(main, "boz", "p=p?B.n:B.v", "p=p?" + dark("B.n", panel) + ":B.v", 1, "device header");
    }

    std::string button = spec.button;
    const auto ax = button.find("r.ax.c");
    button.replace(ax, 6, dark("r.ax.c", panel));
    main = replace_once(main, spec.button, button, "toolbar button");
    main = replace_once(main, spec.panel_hook, std::string("s=") + dark(std::string(spec.panel_hook).substr(2), "i?" + panel + ":" + surface), "control panel");

    for (const char* name : {"myDevice", "recentDocuments", "modelStation"}) {
        std::string icon_from = spec.icon_ctor;
        const auto name_pos = icon_from.find("{name}");
        icon_from.replace(name_pos, 6, name);
        std::string icon_to = icon_from;
        const auto null_pos = icon_to.find(",null,");
        icon_to.replace(null_pos, 6, "," + dark("null", icon) + ",");
        main = replace_once(main, icon_from, icon_to, "home icon");
    }

    main = replace_once(main, std::string(spec.svg_helper) + spec.svg_return,
                        std::string(spec.svg_helper) +
                            "if(window.__orcaDarkActive&&[\"deviceControl\",\"liveCamera\",\"videoCall\",\"exclamationMark\",\"iconFile\"].some(n=>a===\"assets/svgs/device/\"+n+\".svg\"))c=" +
                            icon + ";" + spec.svg_return,
                        "device icons");
    main = replace_once(main, spec.image_helper,
                        std::string(spec.image_helper) +
                            ";if(window.__orcaDarkActive&&[\"assets/images/defaultEmpty.png\",\"assets/images/controlDefault.png\",\"assets/images/deviceNotConnected.webp\",\"assets/images/printtaskDefault.png\"].includes(a)){e=" +
                            color(spec, 210, 210, 206) + ";e.__snorcaPlaceholder=true}",
                        "placeholder tint");
    if (spec.blend_from && spec.blend_to)
        main = replace_once(main, spec.blend_from, spec.blend_to, "placeholder blend");
    return main;
}

const char* kThemeScript = R"JS(
(() => {
  const page = location.pathname;
  const legacy = ["0", "2"].includes(new URLSearchParams(location.search).get("path"));
  const current = /^\/web\/flutter_web\/(home|device_control)\/?$/.test(page);
  if (!legacy && !current) return;
  const dark = new URLSearchParams(location.search).get("dark_mode") === "1";
  window.__orcaDarkActive = dark;
  if (!dark) return;
  document.documentElement.style.backgroundColor = "#2d2d31";
  document.documentElement.style.colorScheme = "dark";
  const meta = document.querySelector('meta[name="theme-color"]');
  if (meta) meta.setAttribute("content", "#2d2d31");
})();
)JS";


struct VideoSpec
{
    const char* version;
    const char* build;
    const char* timer_cb;    // 300 s camera countdown callback
    const char* listener;    // printer online/offline listener on the camera page
    const char* stop_page;   // camera page stop method used by that listener
    const char* page;        // camera page state class
    const char* tab_super;   // didUpdateWidget super call
    const char* user_stop[2];// camera page stop callbacks (pause, stop button)
    const char* stop_ui;
    const char* play;        // "Camera not on" play button callback
    const char* err_set;     // sets the frame-load error state
    const char* retry_btn;   // error overlay restart callback
};

const VideoSpec kVideoBuilds[] = {
    {"1.10.7", "20261207183104", "bCd", "bDr", "CS", "a4S", "b6", {"bDs", "bDt"}, "QJ", "bDy", "bC7", "bCh"},
    {"1.11.4", "20261222150925", "bD_", "bEd", "CV", "a58", "b9", {"bEe", "bEf"}, "QQ", "bEk", "bCU", "bD3"},
};

constexpr const char* kPvOn = "window.__orcaPersistentVideo===!0";
constexpr const char* kPvMarker = "__orcaPvWanted";

const VideoSpec* find_video_build(const std::string& version_json)
{
    const std::string version = json_string_field(version_json, "version");
    const std::string build   = json_string_field(version_json, "build_number");
    for (const VideoSpec& spec : kVideoBuilds) {
        if (version == spec.version && build == spec.build)
            return &spec;
    }
    return nullptr;
}

// Same as replace_in_scope, but the scope ends at the next top-level prototype. Compiled Dart
// puts "\nA." at the start of lines inside a prototype, so the plain "\nA." end is too early.
std::string replace_in_prototype(std::string text, const char* scope, const std::string& from, const std::string& to, const char* label)
{
    const std::string start_token = std::string("A.") + scope + ".prototype={";
    if (count_of(text, start_token) != 1)
        throw std::runtime_error(std::string(label) + " scope missing");
    const auto start = text.find(start_token);
    size_t end = text.size();
    for (size_t pos = text.find("\nA.", start + 1); pos != std::string::npos; pos = text.find("\nA.", pos + 1)) {
        size_t name_end = pos + 3;
        while (name_end < text.size() && (std::isalnum(static_cast<unsigned char>(text[name_end])) || text[name_end] == '_' || text[name_end] == '$'))
            ++name_end;
        if (text.compare(name_end, 12, ".prototype={") == 0) {
            end = pos;
            break;
        }
    }
    std::string part = text.substr(start, end - start);
    if (count_of(part, from) != 1)
        throw std::runtime_error(std::string(label) + " hook changed");
    part.replace(part.find(from), from.size(), to);
    return text.substr(0, start) + part + text.substr(end);
}

// Adds the persistent video feed behaviour to a known Connect bundle. Every hook is checked for
// exactly one match. When the switch is off (window.__orcaPersistentVideo is not true) each hook
// keeps the original behaviour.
std::string patch_main_persistent_video(std::string main, const VideoSpec& spec)
{
    if (main.find(kPvMarker) != std::string::npos)
        return main;
    const std::string on = kPvOn;

    // 1. After the 300 s countdown, cloud mode while not printing renews the feed instead of closing it.
    main = replace_in_prototype(main, spec.timer_cb, "if(q.c){", "if(q.c||" + on + "){", "camera countdown");

    // 2. Printer goes offline: remember that the feed was on. Printer is online again: start it again.
    const std::string listener_old = std::string("A.") + spec.listener + ".prototype={\n$2(a,b){var s\nif(a===!0&&!b){s=this.a\ns.w=!1\ns." +
                                     spec.stop_page + "(!1)}},";
    const std::string listener_new = std::string("A.") + spec.listener + ".prototype={\n$2(a,b){var s\nif(a===!0&&!b){s=this.a\nif(" + on +
                                     "&&s.w===!0)s.__orcaPvWanted=!0\ns.w=!1\ns." + spec.stop_page + "(!1)}\nelse if(a!==!0&&b===!0){s=this.a\nif(" + on +
                                     "&&s.__orcaPvWanted===!0&&s.w!==!0&&s.y!==!0&&s.a.e===!0){s.__orcaPvWanted=!1\nnew A." + spec.play + "(s).$0()}}},";
    main = replace_once(main, listener_old, listener_new, "printer online listener");

    // 3. Leaving the Device tab stops the feed: remember it. Coming back: start it again.
    const std::string tab_old = std::string("aU(a){var s=this\ns.") + spec.tab_super + "(a)\nif(a.e&&!s.a.e&&s.w){";
    const std::string tab_new = std::string("aU(a){var s=this\ns.") + spec.tab_super + "(a)\nif(a.e&&!s.a.e&&s.w){if(" + on + ")s.__orcaPvWanted=!0}\n" +
                                "if(!a.e&&s.a.e&&" + on + "&&s.__orcaPvWanted===!0&&s.w!==!0&&s.y!==!0){s.__orcaPvWanted=!1\nnew A." + spec.play + "(s).$0()}\n" +
                                "if(a.e&&!s.a.e&&s.w){";
    main = replace_in_prototype(main, spec.page, tab_old, tab_new, "device tab switch");

    // 4. A stop from the camera controls is a user choice: do not restart after it.
    for (const char* cb : spec.user_stop) {
        const std::string old_cb = std::string("A.") + cb + ".prototype={\n$0(){this.a." + spec.stop_ui + "()},";
        const std::string new_cb = std::string("A.") + cb + ".prototype={\n$0(){this.a.__orcaPvWanted=!1\nthis.a." + spec.stop_ui + "()},";
        main = replace_once(main, old_cb, new_cb, "camera stop control");
    }

    // 5. Five failed frame loads show an error: retry the camera restart every 10 s while the error stays.
    const std::string err_old = std::string("A.") + spec.err_set + ".prototype={\n$0(){this.a.p2=!0},";
    const std::string err_new = std::string("A.") + spec.err_set + ".prototype={\n$0(){var p=this.a\np.p2=!0\nif(" + on +
                                "&&p.__orcaPvRetryTimer==null){p.__orcaPvRetryTimer=setTimeout(function f(){p.__orcaPvRetryTimer=null\n" +
                                "if(p.c==null||p.p2!==!0||!(" + on + "))return\nnew A." + spec.retry_btn + "(p).$0()\n" +
                                "p.__orcaPvRetryTimer=setTimeout(f,10000)},10000)}},";
    main = replace_once(main, err_old, err_new, "frame error retry");
    return main;
}

} // namespace

std::string append_dark_mode_query(std::string url, bool dark_mode)
{
    if (url.empty())
        return url;

    std::string fragment;
    const auto hash = url.find('#');
    if (hash != std::string::npos) {
        fragment = url.substr(hash);
        url.resize(hash);
    }

    const std::string value = dark_mode ? "1" : "0";
    const auto query = url.find('?');
    if (query == std::string::npos)
        return url + "?dark_mode=" + value + fragment;

    std::string base = url.substr(0, query);
    std::string params = url.substr(query + 1);
    std::string rebuilt;
    size_t start = 0;
    bool replaced = false;
    while (start <= params.size()) {
        const auto amp = params.find('&', start);
        const std::string item = params.substr(start, amp == std::string::npos ? std::string::npos : amp - start);
        if (!item.empty()) {
            if (!rebuilt.empty())
                rebuilt += '&';
            if (item == "dark_mode" || item.rfind("dark_mode=", 0) == 0) {
                rebuilt += "dark_mode=" + value;
                replaced = true;
            } else {
                rebuilt += item;
            }
        }
        if (amp == std::string::npos)
            break;
        start = amp + 1;
    }
    if (!replaced) {
        if (!rebuilt.empty())
            rebuilt += '&';
        rebuilt += "dark_mode=" + value;
    }
    return base + "?" + rebuilt + fragment;
}


const char* kPersistentScript = R"JS(
/* Persistent video feed switch. Reads persistent_video=0/1 from the page URL. No network requests. */
(() => {
  const page = location.pathname;
  const legacy = ["0", "2"].includes(new URLSearchParams(location.search).get("path"));
  const current = /^\/web\/flutter_web\/(home|device_control)\/?$/.test(page);
  if (!legacy && !current) return;
  window.__orcaPersistentVideo = new URLSearchParams(location.search).get("persistent_video") === "1";
})();
)JS";

std::string append_persistent_video_query(std::string url, bool persistent)
{
    if (url.empty())
        return url;

    std::string fragment;
    const auto hash = url.find('#');
    if (hash != std::string::npos) {
        fragment = url.substr(hash);
        url.resize(hash);
    }

    const std::string value = persistent ? "1" : "0";
    const auto query = url.find('?');
    if (query == std::string::npos)
        return url + "?persistent_video=" + value + fragment;

    std::string base = url.substr(0, query);
    std::string params = url.substr(query + 1);
    std::string rebuilt;
    size_t start = 0;
    bool replaced = false;
    while (start <= params.size()) {
        const auto amp = params.find('&', start);
        const std::string item = params.substr(start, amp == std::string::npos ? std::string::npos : amp - start);
        if (!item.empty()) {
            if (!rebuilt.empty())
                rebuilt += '&';
            if (item == "persistent_video" || item.rfind("persistent_video=", 0) == 0) {
                rebuilt += "persistent_video=" + value;
                replaced = true;
            } else {
                rebuilt += item;
            }
        }
        if (amp == std::string::npos)
            break;
        start = amp + 1;
    }
    if (!replaced) {
        if (!rebuilt.empty())
            rebuilt += '&';
        rebuilt += "persistent_video=" + value;
    }
    return base + "?" + rebuilt + fragment;
}

bool prepare_flutter_web_patches(const boost::filesystem::path& flutter_web_dir, std::string* error)
{
    try {
        const auto marker = flutter_web_dir / kMarker;
        const auto main_path = flutter_web_dir / "main.dart.js";
        const auto index_path = flutter_web_dir / "index.html";
        const auto bootstrap_path = flutter_web_dir / "flutter_bootstrap.js";
        const auto version_path = flutter_web_dir / "version.json";
        if (!boost::filesystem::exists(main_path) || !boost::filesystem::exists(index_path) ||
            !boost::filesystem::exists(bootstrap_path) || !boost::filesystem::exists(version_path)) {
            throw std::runtime_error("flutter_web bundle is incomplete");
        }

        std::string main = read_file(main_path);
        std::string html = read_file(index_path);
        std::string bootstrap = read_file(bootstrap_path);
        const std::string version_json = read_file(version_path);

        const bool dark_done = boost::filesystem::exists(marker) && main.find("__orcaDarkActive") != std::string::npos &&
                               html.find("Orca gateway dark mode") != std::string::npos;
        const bool video_done = main.find(kPvMarker) != std::string::npos && html.find("Orca persistent video feed") != std::string::npos;
        if (dark_done && video_done)
            return true;

        const BuildSpec* spec = find_build(version_json);
        const VideoSpec* video_spec = find_video_build(version_json);
        if (spec == nullptr || video_spec == nullptr)
            throw std::runtime_error("unsupported Connect web build");
        if (!dark_done && (sha256_hex(main) != spec->main_sha || sha256_hex(html) != spec->index_sha ||
                           sha256_hex(bootstrap) != spec->bootstrap_sha))
            throw std::runtime_error("Connect web files do not match the known original hashes");

        if (!dark_done) {
            main = patch_main(main, *spec);
            html = replace_once(html, "</head>",
                                std::string("<!-- Orca gateway dark mode -->\n<script>\n") + kThemeScript + "\n</script>\n</head>",
                                "index head");
        }
        if (!video_done) {
            main = patch_main_persistent_video(main, *video_spec);
            html = replace_once(html, "</head>",
                                std::string("<!-- Orca persistent video feed -->\n<script>\n") + kPersistentScript + "\n</script>\n</head>",
                                "index head video");
        }

        const std::string stamp = sha256_hex(std::string(kThemeScript) + kPersistentScript + main).substr(0, 12);
        const std::string cache = "main.dart.js?orcaPatch=" + stamp;
        // Replace plain or previously stamped references.
        for (const auto& pattern : {std::regex("\"main\\.dart\\.js(\\?orca[A-Za-z]+=[0-9a-f]+)?\""),
                                    std::regex("\"mainJsPath\":\"main\\.dart\\.js(\\?orca[A-Za-z]+=[0-9a-f]+)?\"")}) {
            html = std::regex_replace(html, pattern, "\"" + cache + "\"");
        }
        bootstrap = std::regex_replace(bootstrap, std::regex("\"mainJsPath\":\"main\\.dart\\.js(\\?orca[A-Za-z]+=[0-9a-f]+)?\""),
                                       "\"mainJsPath\":\"" + cache + "\"");
        html = std::regex_replace(html, std::regex("href=\"main\\.dart\\.js(\\?orca[A-Za-z]+=[0-9a-f]+)?\""), "href=\"" + cache + "\"");
        if (bootstrap.find(cache) == std::string::npos)
            throw std::runtime_error("bootstrap hook changed");

        write_file(main_path, main);
        write_file(index_path, html);
        write_file(bootstrap_path, bootstrap);
        write_file(marker, std::string("{\"version\":\"") + spec->version + "\",\"build\":\"" + spec->build + "\",\"stamp\":\"" + stamp +
                               "\",\"persistent_video\":true}");
        BOOST_LOG_TRIVIAL(info) << "patched Connect " << spec->version << " Home/Device pages for dark mode and persistent video feed";
        return true;
    } catch (const std::exception& ex) {
        if (error)
            *error = ex.what();
        BOOST_LOG_TRIVIAL(warning) << "Home/Device page patches were not applied: " << ex.what();
        return false;
    }
}

bool prepare_flutter_web_dark_mode(const boost::filesystem::path& flutter_web_dir, std::string* error)
{
    return prepare_flutter_web_patches(flutter_web_dir, error);
}

}} // namespace Slic3r::Gateway
