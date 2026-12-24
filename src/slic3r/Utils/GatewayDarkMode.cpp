#include "GatewayDarkMode.hpp"

#include <boost/filesystem/fstream.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/log/trivial.hpp>
#include <openssl/sha.h>

#include <fstream>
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

bool prepare_flutter_web_dark_mode(const boost::filesystem::path& flutter_web_dir, std::string* error)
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

        const std::string current_main = read_file(main_path);
        const std::string current_index = read_file(index_path);
        if (boost::filesystem::exists(marker) && current_main.find("__orcaDarkActive") != std::string::npos &&
            current_index.find("Orca gateway dark mode") != std::string::npos)
            return true;

        const BuildSpec* spec = find_build(read_file(version_path));
        if (spec == nullptr)
            throw std::runtime_error("unsupported Connect web build");
        if (sha256_hex(current_main) != spec->main_sha || sha256_hex(current_index) != spec->index_sha ||
            sha256_hex(read_file(bootstrap_path)) != spec->bootstrap_sha)
            throw std::runtime_error("Connect web files do not match the known original hashes");

        const std::string patched_main = patch_main(current_main, *spec);
        const std::string stamp = sha256_hex(std::string(kThemeScript) + patched_main).substr(0, 12);
        std::string html = current_index;
        html = replace_once(html, "</head>",
                            std::string("<!-- Orca gateway dark mode -->\n<script>\n") + kThemeScript + "\n</script>\n</head>",
                            "index head");
        const std::string cache = "main.dart.js?orcaDark=" + stamp;
        for (const char* quoted : {"\"main.dart.js\"", "href=\"main.dart.js\""}) {
            size_t pos = 0;
            while ((pos = html.find(quoted, pos)) != std::string::npos) {
                const std::string replacement = std::string(quoted).find("href=") == 0 ? "href=\"" + cache + "\"" : "\"" + cache + "\"";
                html.replace(pos, std::char_traits<char>::length(quoted), replacement);
                pos += replacement.size();
            }
        }
        std::string bootstrap = replace_once(read_file(bootstrap_path), "\"mainJsPath\":\"main.dart.js\"",
                                             "\"mainJsPath\":\"" + cache + "\"", "bootstrap");

        write_file(main_path, patched_main);
        write_file(index_path, html);
        write_file(bootstrap_path, bootstrap);
        write_file(marker, std::string("{\"version\":\"") + spec->version + "\",\"build\":\"" + spec->build + "\",\"stamp\":\"" + stamp + "\"}");
        BOOST_LOG_TRIVIAL(info) << "patched Connect " << spec->version << " Home/Device pages for dark mode";
        return true;
    } catch (const std::exception& ex) {
        if (error)
            *error = ex.what();
        BOOST_LOG_TRIVIAL(warning) << "Home/Device dark mode was not applied: " << ex.what();
        return false;
    }
}

}} // namespace Slic3r::Gateway
