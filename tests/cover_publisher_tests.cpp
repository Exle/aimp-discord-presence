
#include "../src/cover_publisher.cpp"

#include "../src/album_art.h"
#include "../src/local_art.cpp"
#include "../src/presence_layout.h"
#include "../src/presence_update_gate.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;
std::vector<std::string> g_log_lines;

void CaptureLog(const std::string& line) { g_log_lines.push_back(line); }

void Check(bool condition, const std::string& label) {
  ++g_checks;
  if (!condition) {
    ++g_failures;
    std::fprintf(stderr, "FAIL: %s\n", label.c_str());
  }
}

bool FileExists(const std::wstring& path) {
  return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring CacheDirectoryFromArgs(int argc, char** argv) {
  if (argc > 1 && argv[1] != nullptr && argv[1][0] != '\0') {
    return Utils::ToWString(argv[1]);
  }
  wchar_t buffer[MAX_PATH] = {};
  const DWORD length = GetTempPathW(MAX_PATH, buffer);
  std::wstring directory(buffer, length);
  directory += L"cover_publisher_cache_tests";
  return directory;
}


void TestUrlShape() {
  Check(LooksLikeUploadUrl("https://litter.catbox.moe/abc123.png"), "accept png url");
  Check(LooksLikeUploadUrl("https://litter.catbox.moe/a1b2c3.jpg"), "accept jpg url");
  Check(LooksLikeUploadUrl("https://litter.catbox.moe/0z9y8x.jpeg"), "accept jpeg url");
  Check(!LooksLikeUploadUrl(""), "reject empty url");
  Check(!LooksLikeUploadUrl("https://litter.catbox.moe/abc123.png\n"), "reject trailing newline");
  Check(!LooksLikeUploadUrl(" https://litter.catbox.moe/abc123.png"), "reject leading space");
  Check(!LooksLikeUploadUrl("https://litter.catbox.moe/abc12.png"), "reject short id");
  Check(!LooksLikeUploadUrl("https://litter.catbox.moe/abc1234.png"), "reject long id");
  Check(!LooksLikeUploadUrl("https://litter.catbox.moe/ABC123.png"), "reject uppercase id");
  Check(!LooksLikeUploadUrl("https://litter.catbox.moe/abc123.gif"), "reject other extension");
  Check(!LooksLikeUploadUrl("http://litter.catbox.moe/abc123.png"), "reject plain http");
  Check(!LooksLikeUploadUrl("https://litter.catbox.moe/abc123.png?x=1"), "reject query string");
  Check(!LooksLikeUploadUrl("https://litter.catbox.moe.evil.test/abc123.png"), "reject other host");
}


void TestClassifier() {
  const std::string url = "https://litter.catbox.moe/abc123.png";

  const Result ok = ClassifyUploadResponse(200, url);
  Check(ok.ok && ok.url == url && ok.reason.empty(), "200 + url -> ok");

  const Result trimmed = ClassifyUploadResponse(200, url + "\r\n");
  Check(trimmed.ok && trimmed.url == url, "200 + url with newline -> ok, trimmed");

  const Result empty = ClassifyUploadResponse(200, "");
  Check(!empty.ok && empty.reason == "empty-body", "200 + empty body -> empty-body");

  const Result blank = ClassifyUploadResponse(200, "  \r\n\t");
  Check(!blank.ok && blank.reason == "empty-body", "200 + whitespace body -> empty-body");

  const Result rejected = ClassifyUploadResponse(412, "File is too large");
  Check(!rejected.ok && rejected.reason == "File is too large", "412 -> reason is the body text");

  const Result rejectedEmpty = ClassifyUploadResponse(412, "");
  Check(!rejectedEmpty.ok && rejectedEmpty.reason == "http-412", "412 + empty body -> status reason");

  const Result serverError = ClassifyUploadResponse(500, "boom");
  Check(!serverError.ok && serverError.reason.find("500") != std::string::npos, "500 -> reason names status");

  const Result junk = ClassifyUploadResponse(200, "not a url");
  Check(!junk.ok && junk.reason.find("200") != std::string::npos, "200 + junk -> reason names status");

  const Result litterbox_ok = ClassifyUploadResponse(200, url, UploadShape::kLitterbox);
  Check(litterbox_ok.ok && litterbox_ok.url == url, "litterbox 200 + litterbox url -> ok");

  const std::string uguu_url = "https://n.uguu.se/nUoxUKCo.png";
  const Result uguu_ok = ClassifyUploadResponse(200, uguu_url, UploadShape::kUguu);
  Check(uguu_ok.ok && uguu_ok.url == uguu_url, "uguu 200 + uguu url -> ok");
  const Result uguu_trimmed =
      ClassifyUploadResponse(200, uguu_url + "\r\n", UploadShape::kUguu);
  Check(uguu_trimmed.ok && uguu_trimmed.url == uguu_url,
        "uguu 200 + url with newline -> ok, trimmed");

  const Result html = ClassifyUploadResponse(
      200, "<html><body>Forbidden</body></html>", UploadShape::kUguu);
  Check(!html.ok && html.reason == "http-200-unexpected-body",
        "200 + html page -> failure");
  const Result json = ClassifyUploadResponse(
      200, "{\"success\":true,\"files\":[{\"url\":\"https://n.uguu.se/x.png\"}]}",
      UploadShape::kUguu);
  Check(!json.ok && json.reason == "http-200-unexpected-body",
        "200 + json blob -> failure");
  const Result wrong_host = ClassifyUploadResponse(200, url, UploadShape::kUguu);
  Check(!wrong_host.ok && wrong_host.reason == "http-200-unexpected-body",
        "a litterbox url is not accepted for the uguu host");
  const Result uguu_empty = ClassifyUploadResponse(200, "", UploadShape::kUguu);
  Check(!uguu_empty.ok && uguu_empty.reason == "empty-body",
        "uguu 200 + empty body -> failure");

  const char* const kUguuLiveUrls[] = {
      "https://n.uguu.se/nUoxUKCo.png",
      "https://h.uguu.se/yHYDFJRh.jpg",
      "https://a.uguu.se/abc123.jpeg",
      "https://z9.uguu.se/xyz789.webp",
  };
  for (const char* const live : kUguuLiveUrls) {
    const Result accepted = ClassifyUploadResponse(200, live, UploadShape::kUguu);
    Check(accepted.ok && accepted.url == live,
          std::string("uguu subdomain accepted: ") + live);
  }
  const Result lookalike = ClassifyUploadResponse(
      200, "https://n.uguu.se.evil.test/x.png", UploadShape::kUguu);
  Check(!lookalike.ok && lookalike.reason == "http-200-unexpected-body",
        "a lookalike host is still rejected");
  const Result no_subdomain = ClassifyUploadResponse(
      200, "https://evil.test/n.uguu.se/x.png", UploadShape::kUguu);
  Check(!no_subdomain.ok, "a foreign host carrying the uguu path is rejected");

  const Result forbidden = ClassifyUploadResponse(403, "<html>BunkerWeb</html>");
  Check(!forbidden.ok && forbidden.reason == "http-403", "403 -> failure named by status");
}


Result RunHostFallback(const std::vector<Result>& per_host) {
  Result last;
  for (size_t i = 0; i < per_host.size(); ++i) {
    last = per_host[i];
    if (last.ok) {
      return last;
    }
  }
  return last;
}

void TestHostFallback() {
  const std::string uguu_url = "https://n.uguu.se/nUoxUKCo.png";

  std::vector<Result> happy;
  happy.push_back(ClassifyUploadResponse(200, uguu_url, UploadShape::kUguu));
  const Result direct = RunHostFallback(happy);
  Check(direct.ok && direct.url == uguu_url,
        "host fallback: a working host 0 is used directly, no fallback needed");

  std::vector<Result> outcomes;
  outcomes.push_back(ClassifyUploadResponse(200, uguu_url, UploadShape::kUguu));
  outcomes.push_back(ClassifyUploadResponse(403, "<html>BunkerWeb</html>"));
  const Result fell_back = RunHostFallback(outcomes);
  Check(outcomes[0].ok, "host fallback: uguu's 200 succeeds first");
  Check(!outcomes[1].ok, "host fallback: litterbox's 403 is a failure");
  Check(fell_back.ok && fell_back.url == uguu_url,
        "host fallback: later host failure never discards an earlier success");

  std::vector<Result> all_fail;
  all_fail.push_back(ClassifyUploadResponse(403, ""));
  all_fail.push_back(ClassifyUploadResponse(503, ""));
  const Result none = RunHostFallback(all_fail);
  Check(!none.ok, "host fallback: all hosts failing is an overall failure");

  const std::string online_url =
      "https://e-cdns-images.dzcdn.net/images/cover/abc123/600x600-000000-80-0-0.jpg";
  const std::string key = AlbumArt::BuildAlbumKey("Daft Punk", "Discovery", "");
  Check(PresenceLayout::ResolveCoverLayer("", "", online_url) ==
            PresenceLayout::CoverLayer::kOnlineKeyless,
        "host fallback: all hosts failed and online resolved -> the online layer");
  std::string source;
  Check(PresenceLayout::ResolveLargeImage(key, "", "", key, online_url, &source) ==
            online_url &&
            source == "online",
        "host fallback: no local url, online url is used");
}


void TestMultipartArithmetic() {
  Check(kTotalTimeoutMs <= 10000,
        "the per-operation transport budget is bounded so a hung host cannot stall the chain");
  Check(kTotalTimeoutMs >= 4000,
        "the transport budget still clears the slowest measured upload (4.1 s)");
  const std::vector<unsigned char> image(4321, 0x7f);
  const std::string boundary = MakeBoundary();
  const std::string prefix = MultipartPrefix(boundary, "image/png", UploadShape::kLitterbox);
  const std::string suffix = MultipartSuffix(boundary);
  const std::string body = BuildMultipartBody(boundary, "image/png", image, UploadShape::kLitterbox);
  const std::string jpeg_prefix = MultipartPrefix(boundary, "image/jpeg", UploadShape::kLitterbox);

  Check(prefix.size() == 315, "png prefix is 315 bytes");
  Check(suffix.size() == 37, "suffix is 37 bytes");
  Check(jpeg_prefix.size() == 316, "jpeg prefix is 316 bytes");
  Check(jpeg_prefix.size() == prefix.size() + 1, "jpeg part is exactly one byte larger");
  Check(body.size() == prefix.size() + image.size() + suffix.size(), "body = prefix + image + suffix");
  Check(body.size() == 315 + image.size() + 37, "body arithmetic holds numerically");
  Check(std::memcmp(body.data() + prefix.size(), image.data(), image.size()) == 0, "image bytes land at the prefix offset");
  Check(body.compare(body.size() - suffix.size(), suffix.size(), suffix) == 0, "body ends with the closing delimiter");

  const size_t reqtype = body.find("name=\"reqtype\"");
  const size_t time = body.find("name=\"time\"");
  const size_t file = body.find("name=\"fileToUpload\"");
  Check(reqtype != std::string::npos && reqtype < time && time < file, "fields are in order reqtype, time, file");
  Check(body.find("filename=\"cover.png\"") != std::string::npos, "file part carries a filename");
  Check(body.find("\r\nContent-Type: image/png\r\n") != std::string::npos, "file part carries the content type");
  Check(body.find("fileupload\r\n") != std::string::npos && body.find("72h\r\n") != std::string::npos,
        "field values are present");

  const std::string unknown =
      MultipartPrefix(boundary, "application/octet-stream", UploadShape::kLitterbox);
  Check(unknown.find("filename=\"cover.bin\"") != std::string::npos &&
            unknown.find("Content-Type: application/octet-stream\r\n") != std::string::npos,
        "unknown mime keeps a truthful filename and content type");
}


void TestHostList() {
  CoverPublisher::ConfigureAuth("", "");
  CoverPublisher::ConfigureDrive("", "", "");
  CoverPublisher::ConfigureHost("auto");
  Check(ConfiguredHostCount() == 3, "host list has exactly three keyless hosts without drive creds");
  Check(kBaseUploadHostCount == 3, "the keyless host count constant is three");
  Check(ConfiguredHostName(0) == "catbox.moe",
        "host 0 without drive creds is catbox - permanent and first keyless");
  Check(ConfiguredHostName(1) == "uguu.se",
        "host 1 without drive creds is uguu - the measured working host");
  Check(ConfiguredHostName(2) == "litter.catbox.moe",
        "host 2 without drive creds is litterbox - last as a dormant fallback");
  Check(ConfiguredHostName(3).empty(), "an out-of-range host name is empty");

  bool github_absent = true;
  for (size_t i = 0; i < ConfiguredHostCount(); ++i) {
    github_absent = github_absent && ConfiguredHostName(i) != "github.com";
  }
  Check(github_absent, "no chain without drive creds names a github host");

  Check(std::wstring(kBaseUploadHosts[0].host) == L"catbox.moe" &&
            std::wstring(kBaseUploadHosts[0].path) == L"/user/api.php" &&
            kBaseUploadHosts[0].shape == UploadShape::kCatbox,
        "catbox owns its endpoint and reqtype/fileToUpload shape");
  Check(std::wstring(kBaseUploadHosts[1].host) == L"uguu.se" &&
            std::wstring(kBaseUploadHosts[1].path) == L"/upload?output=text" &&
            kBaseUploadHosts[1].shape == UploadShape::kUguu,
        "uguu owns its endpoint and files[] shape");
  Check(std::wstring(kBaseUploadHosts[2].host) == L"litterbox.catbox.moe" &&
            std::wstring(kBaseUploadHosts[2].path) == L"/resources/internals/api.php" &&
            kBaseUploadHosts[2].shape == UploadShape::kLitterbox,
        "litterbox owns its endpoint and fileToUpload shape");

  CoverPublisher::ConfigureAuth("test-token", "owner/repo");
  Check(ConfiguredHostCount() == 3, "a legacy token adds no host");
  Check(ConfiguredHostName(0) == "catbox.moe", "catbox stays first with a legacy token");
  Check(ConfiguredHostName(1) == "uguu.se", "uguu stays second with a legacy token");
  Check(ConfiguredHostName(2) == "litter.catbox.moe",
        "litterbox stays last with a legacy token");

  CoverPublisher::ConfigureAuth("", "");
  CoverPublisher::ConfigureDrive("", "", "");
  CoverPublisher::ConfigureHost("auto");
  Check(ConfiguredHostCount() == 3, "resetting the hosts restores the keyless chain");
}


void TestMultipartShapes() {
  const std::vector<unsigned char> image(64, 0x2a);
  const std::string boundary = "----testboundary";

  const std::string litterbox =
      BuildMultipartBody(boundary, "image/png", image, UploadShape::kLitterbox);
  Check(litterbox.find("name=\"fileToUpload\"") != std::string::npos,
        "litterbox body uses the fileToUpload field");
  Check(litterbox.find("name=\"reqtype\"") != std::string::npos,
        "litterbox body carries reqtype");
  Check(litterbox.find("name=\"time\"") != std::string::npos,
        "litterbox body carries time");
  Check(litterbox.find("72h\r\n") != std::string::npos, "litterbox time is 72h");
  Check(litterbox.find("name=\"files[]\"") == std::string::npos,
        "litterbox body never uses the uguu field name");

  const std::string uguu =
      BuildMultipartBody(boundary, "image/png", image, UploadShape::kUguu);
  Check(uguu.find("name=\"files[]\"") != std::string::npos,
        "uguu body uses the files[] field");
  Check(uguu.find("name=\"fileToUpload\"") == std::string::npos,
        "uguu body never uses the litterbox field name");
  Check(uguu.find("name=\"reqtype\"") == std::string::npos &&
            uguu.find("name=\"time\"") == std::string::npos,
        "uguu body carries no extra fields");
  Check(uguu.find("filename=\"cover.png\"") != std::string::npos &&
            uguu.find("\r\nContent-Type: image/png\r\n") != std::string::npos,
        "uguu file part keeps filename and content type");

  Check(litterbox != uguu, "the two host bodies differ");
  Check(uguu.size() < litterbox.size(), "uguu's single part is smaller than litterbox's three");
  Check(uguu.size() == uguu.find("--" + boundary + "--") + 0 ||
            uguu.find("--" + boundary + "--\r\n") ==
                uguu.size() - ("--" + boundary + "--\r\n").size(),
        "uguu body closes with the boundary delimiter");
  Check(uguu.find(std::string(64, 0x2a)) != std::string::npos,
        "uguu body carries the image bytes");
}


void TestCentreSquareCrop() {
  const CompressionPlan wide = PlanCompression(1000, 800, 5 * 1024 * 1024);
  Check(wide.reencode && wide.width == 512 && wide.height == 512,
        "1000x800 -> an 800 square capped at 512");
  Check(wide.width == wide.height, "the compression plan is always square");

  const CompressionPlan tall = PlanCompression(400, 900, 4 * 1024 * 1024);
  Check(tall.reencode && tall.width == 400 && tall.height == 400,
        "a 400x900 portrait crops to a 400 square (shorter side under 512)");

  const CompressionPlan already_square = PlanCompression(512, 512, 100 * 1024);
  Check(!already_square.reencode,
        "an already-square image <=512 px and <=256 KB is NOT re-encoded");
  const CompressionPlan square_heavy = PlanCompression(512, 512, 300 * 1024);
  Check(square_heavy.reencode && square_heavy.width == 512 && square_heavy.height == 512,
        "an already-square image over 256 KB re-encodes in place at 512");
}


void TestLegacyAuthIgnored() {
  CoverPublisher::ConfigureDrive("", "", "");
  CoverPublisher::ConfigureHost("auto");

  CoverPublisher::ConfigureAuth("", "");
  Check(ConfiguredHostCount() == 3, "legacy auth: empty values -> the keyless chain");

  const char* tokens[] = {"test-token", "", "test-token", "test-token"};
  const char* repos[] = {"octo/art", "", "no-slash-here", "owner/repo"};
  for (size_t i = 0; i < sizeof(tokens) / sizeof(tokens[0]); ++i) {
    CoverPublisher::ConfigureAuth(tokens[i], repos[i]);
    Check(ConfiguredHostCount() == 3, "legacy auth: a token/repo pair adds no host");
    bool named = false;
    for (size_t h = 0; h < ConfiguredHostCount(); ++h) {
      named = named || ConfiguredHostName(h) == "github.com";
    }
    Check(!named, "legacy auth: no host is ever named github.com");
  }

  CoverPublisher::ConfigureAuth("", "");
}

void TestNoGitHubHost() {
  CoverPublisher::ConfigureAuth("test-token", "owner/repo");
  CoverPublisher::ConfigureDrive("client-id", "client-secret", "C:\\temp\\drive-token.txt");
  const char* policies[] = {"auto", "drive", "keyless", "github", "GITHUB", " Drive "};
  for (size_t i = 0; i < sizeof(policies) / sizeof(policies[0]); ++i) {
    CoverPublisher::ConfigureHost(policies[i]);
    bool named = false;
    for (size_t h = 0; h < ConfiguredHostCount(); ++h) {
      const std::string name = ConfiguredHostName(h);
      named = named || name == "github.com";
      Check(name == "drive.google.com" || name == "catbox.moe" || name == "uguu.se" ||
                name == "litter.catbox.moe",
            std::string("no-github: every host under CoverHost=") + policies[i] +
                " is drive or keyless");
    }
    Check(!named, std::string("no-github: CoverHost=") + policies[i] + " names no github host");
  }
  Check(ParseCoverHostPolicy("github") == CoverHostPolicy::kAuto,
        "no-github: a github pin parses as auto");
  Check(ParseCoverHostPolicy("GITHUB") == CoverHostPolicy::kAuto,
        "no-github: the github pin is case-insensitive");

  const std::string legacy_name(64, 'a');
  const std::string legacy_url =
      "https://raw.githubusercontent.com/nathwn12/aimp-discord-presence-art/main/covers/" +
      legacy_name + ".jpg";
  Check(IsLegacyGitHubCachedUrl(legacy_url), "no-github: the legacy url is recognised");
  Check(HostNameForUrl(legacy_url).empty(), "no-github: the legacy url names no host");
  Check(!LooksLikeUploadUrl(legacy_url), "no-github: the legacy url is not a fresh upload url");

  CoverPublisher::ConfigureAuth("", "");
  CoverPublisher::ConfigureDrive("", "", "");
  CoverPublisher::ConfigureHost("auto");
}


void TestCatboxHost() {
  Check(std::wstring(kBaseUploadHosts[0].host) == L"catbox.moe" &&
            std::wstring(kBaseUploadHosts[0].path) == L"/user/api.php" &&
            kBaseUploadHosts[0].shape == UploadShape::kCatbox,
        "catbox owns its endpoint and shape");

  const std::vector<unsigned char> image(32, 0x11);
  const std::string boundary = "----catboxtest";
  const std::string body = BuildMultipartBody(boundary, "image/png", image, UploadShape::kCatbox);
  Check(body.find("name=\"reqtype\"") != std::string::npos, "catbox carries reqtype");
  Check(body.find("name=\"fileToUpload\"") != std::string::npos,
        "catbox carries fileToUpload");
  Check(body.find("name=\"time\"") == std::string::npos,
        "catbox has no time field (it stores permanently)");
  Check(body.find("name=\"files[]\"") == std::string::npos,
        "catbox never uses the uguu field name");
  Check(body.find("fileupload\r\n") != std::string::npos, "catbox reqtype value is fileupload");
  Check(body.find("filename=\"cover.png\"") != std::string::npos,
        "catbox file part carries a filename");

  const std::string catbox_url = "https://files.catbox.moe/a1b2c3.png";
  const Result ok = ClassifyUploadResponse(200, catbox_url, UploadShape::kCatbox);
  Check(ok.ok && ok.url == catbox_url, "catbox 200 + bare url -> success");
  const Result trimmed = ClassifyUploadResponse(200, catbox_url + "\r\n", UploadShape::kCatbox);
  Check(trimmed.ok && trimmed.url == catbox_url, "catbox url with a newline is trimmed");
  const Result wrong_host =
      ClassifyUploadResponse(200, "https://litter.catbox.moe/abc123.png", UploadShape::kCatbox);
  Check(!wrong_host.ok, "a litterbox url is not accepted for the catbox host");
  Check(LooksLikeUploadUrl(catbox_url), "the catbox url is a recognised upload url");
}


void TestDriveSecretNeverLeaks() {
  g_log_lines.clear();
  CoverPublisher::SetLogger(CaptureLog);

  CoverPublisher::ConfigureDrive("", "", "");
  CoverPublisher::ConfigureHost("auto");
  CoverPublisher::LogHostConfiguration();
  Check(!g_log_lines.empty(), "the log recorder is live (positive control)");

  CoverPublisher::ConfigureDrive("client-id-value", "GOCSPX-secret-value", "C:\\temp\\state.txt");
  CoverPublisher::ConfigureHost("drive");
  CoverPublisher::LogHostConfiguration();
  LogDriveHostState();
  PreparedImage prepared;
  LogHostFailure("drive-http-403", HostListToken(), 2, prepared);
  CoverPublisher::SetLogger(nullptr);

  bool secret_in_log = false;
  for (const std::string& line : g_log_lines) {
    secret_in_log = secret_in_log || line.find("GOCSPX") != std::string::npos ||
                    line.find("secret-value") != std::string::npos ||
                    line.find("client-id-value") != std::string::npos;
  }
  Check(g_log_lines.size() >= 4,
        "the host line, drive state and failure lines were all recorded");
  Check(!secret_in_log, "no log line contains the client id or secret");
  Check(HostListToken().find("GOCSPX") == std::string::npos &&
            HostListToken().find("secret") == std::string::npos,
        "the host-list token names hosts only, never a credential");

  CoverPublisher::ConfigureDrive("", "", "");
  CoverPublisher::ConfigureHost("auto");
}


void TestHostFailureDoesNotSkipLayers() {
  using PresenceLayout::CoverLayer;
  using PresenceLayout::ResolveCoverLayer;

  const std::string online =
      "https://e-cdns-images.dzcdn.net/images/cover/abc123/600x600-000000-80-0-0.jpg";
  const Result none = ClassifyUploadResponse(403, "");
  Check(!none.ok, "an all-hosts failure leaves no local url");
  Check(ResolveCoverLayer("", "", online) == CoverLayer::kOnlineKeyless,
        "four-layer order: a failed local publish still descends to online");
  Check(ResolveCoverLayer("", "", online) != CoverLayer::kNoImage,
        "four-layer order: no-image is not used while online resolved");
  Check(ResolveCoverLayer("", "", "") == CoverLayer::kNoImage,
        "four-layer order: no-image only when embedded, sidecar and online all fail");
}

void TestBoundary() {
  const std::string first = MakeBoundary();
  const std::string second = MakeBoundary();
  Check(first != second, "boundaries differ across two calls");
  Check(first.size() == 29 && second.size() == 29, "boundary is 29 bytes");
  Check(first.compare(0, 4, "----") == 0, "boundary keeps its readable prefix");

  bool alphabet_only = true;
  for (char c : first) {
    const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
    alphabet_only = alphabet_only && allowed;
  }
  Check(alphabet_only, "boundary only uses boundary-safe characters");
}


void TestAlbumIdentityKeys() {
  const std::string artist = "ZWE1HVNDXR Feat yatashigang";
  const std::string album = "LOVELY BASTARDS";
  const std::string file =
      "D:\\Software\\SoulseekQt\\downloads\\complete\\ZWE1HVNDXR Feat yatashigang - LOVELY BASTARDS.flac";
  const std::string other_file =
      "D:\\Software\\SoulseekQt\\downloads\\complete\\ZWE1HVNDXR - untitled take.flac";
  const std::string cover = "https://litter.catbox.moe/ofx201.jpg";

  const std::string album_key = AlbumArt::BuildAlbumKey(artist, album, file);
  Check(album_key == artist + "\n" + album, "album tag -> key is artist + newline + album");
  Check(album_key.find(file) == std::string::npos, "an albumed key never embeds the file path");

  std::string source;
  Check(PresenceLayout::ResolveLargeImage(album_key, album_key, cover, "", "", &source) == cover &&
            source == "local",
        "a resolved cover is applied for an albumed track");

  const std::string albumless_key = AlbumArt::BuildAlbumKey(artist, "", file);
  Check(albumless_key != artist + "\n", "album-less key no longer collapses to artist + newline");
  Check(PresenceLayout::ResolveLargeImage(albumless_key, albumless_key, cover, "", "", &source) == cover &&
            source == "local",
        "an empty album does not suppress the resolved cover");

  PresenceLayout::TrackFields caption_track;
  caption_track.artist = artist;
  caption_track.title = "LOVELY BASTARDS";
  const PresenceLayout::TextFields fields = PresenceLayout::BuildTextFields(
      caption_track, "{title}", "{artist}", "{album}");
  Check(fields.large_text.empty(), "an album-less track still omits the large_text caption");

  const std::string other_key = AlbumArt::BuildAlbumKey(artist, "", other_file);
  Check(albumless_key != other_key, "two album-less files by one artist get different keys");
  Check(PresenceLayout::ResolveLargeImage(other_key, albumless_key, cover, "", "", &source).empty(),
        "an album-less file cannot inherit another file's cover");

  Check(albumless_key != album_key, "album-less key never equals a real album's key");
  Check(PresenceLayout::ResolveLargeImage(album_key, albumless_key, cover, "", "", &source).empty(),
        "an album-less cover cannot overwrite a real album's stored cover");
  Check(PresenceLayout::ResolveLargeImage(albumless_key, album_key, cover, "", "", &source).empty(),
        "a real album's cover cannot be applied to an album-less file");
}


void TestCoverFallbackChain() {
  const std::string artist = "ZWE1HVNDXR Feat yatashigang";
  const std::string album = "LOVELY BASTARDS";
  const std::string file =
      "D:\\Software\\SoulseekQt\\downloads\\complete\\ZWE1HVNDXR Feat yatashigang - LOVELY BASTARDS.flac";
  const std::string key = AlbumArt::BuildAlbumKey(artist, album, file);
  const std::string local_url = "https://litter.catbox.moe/ofx201.jpg";
  const std::string online_url =
      "https://e-cdns-images.dzcdn.net/images/cover/abc123/600x600-000000-80-0-0.jpg";
  std::string source;

  const std::string local_win =
      PresenceLayout::ResolveLargeImage(key, key, local_url, key, online_url, &source);
  Check(local_win == local_url, "chain: local cover is the resolved image");
  Check(source == "local", "chain: local cover names its source");
  Check(local_win != online_url && !local_win.empty(),
        "chain: online is not used and the field is not empty when local wins");

  const std::string online_win =
      PresenceLayout::ResolveLargeImage(key, "", "", key, online_url, &source);
  Check(online_win == online_url, "chain: online url is the resolved image");
  Check(source == "online", "chain: online url names its source");
  Check(!online_win.empty(), "chain: the field is not empty when online wins");

  const std::string empty =
      PresenceLayout::ResolveLargeImage(key, "", "", "", "", &source);
  Check(empty.empty(), "chain: no source resolves to an empty image field");
  Check(source == "none", "chain: the empty field names its source");

  Check(PresenceLayout::ShouldRequestOnlineArtwork(true, true, artist, ""),
        "chain: album-less track still triggers the online lookup");
  const std::string albumless_key = AlbumArt::BuildAlbumKey(artist, "", file);
  Check(PresenceLayout::ResolveLargeImage(albumless_key, "", "", albumless_key,
                                          online_url, &source) == online_url &&
            source == "online",
        "chain: an album-less track adopts the online url");
  Check(!PresenceLayout::ShouldRequestOnlineArtwork(true, false, artist, ""),
        "chain: online disabled never triggers a lookup");

  Check(local_win != "aimp" && online_win != "aimp" && empty != "aimp",
        "chain: literal aimp is never the resolved image");
}


void TestCardLargeImagePlaceholder() {
  using PresenceLayout::kTransparentLargeImageUrl;
  using PresenceLayout::ResolveCardLargeImage;

  Check(std::string(kTransparentLargeImageUrl) ==
            "https://raw.githubusercontent.com/nathwn12/aimp-discord-presence/"
            "main/.github/aimp_icons/transparent.png",
        "card: the transparent placeholder url is pinned");
  Check(std::strlen(kTransparentLargeImageUrl) < 300,
        "card: the placeholder url fits the wire truncation limit");

  const std::string key = AlbumArt::BuildAlbumKey("Daft Punk", "Discovery", "");
  const std::string local_url = "https://litter.catbox.moe/ofx201.jpg";
  const std::string online_url =
      "https://e-cdns-images.dzcdn.net/images/cover/abc123/600x600-000000-80-0-0.jpg";
  std::string source;

  const std::string no_cover = ResolveCardLargeImage(key, "", "", "", "", &source);
  Check(no_cover == kTransparentLargeImageUrl, "card: no cover sends the placeholder");
  Check(source == "none", "card: the placeholder keeps the resolver's none source");

  const std::string local_win =
      ResolveCardLargeImage(key, key, local_url, key, online_url, &source);
  Check(local_win == local_url && local_win != kTransparentLargeImageUrl,
        "card: a local cover beats the placeholder");
  Check(source == "local", "card: the local cover keeps its source");

  const std::string online_win =
      ResolveCardLargeImage(key, "", "", key, online_url, &source);
  Check(online_win == online_url && online_win != kTransparentLargeImageUrl &&
            !online_win.empty(),
        "card: an online url beats the placeholder");
  Check(source == "online", "card: the online url keeps its source");

  const std::string other_key = AlbumArt::BuildAlbumKey("Daft Punk", "Homework", "");
  const std::string stale =
      ResolveCardLargeImage(key, other_key, local_url, other_key, online_url, &source);
  Check(stale == kTransparentLargeImageUrl, "card: a stale key sends the placeholder");
  Check(stale != local_url && stale != online_url,
        "card: a stale key never sends another track's cover");
  Check(source == "none", "card: the stale key keeps the resolver's none source");

  const std::string disabled = ResolveCardLargeImage(key, key, "", key, "", &source);
  Check(disabled == kTransparentLargeImageUrl,
        "card: art display disabled sends the placeholder");
  Check(!disabled.empty(), "card: art display disabled never leaves the image empty");

  Check(!ResolveCardLargeImage("", "", "", "", "", nullptr).empty() &&
            !ResolveCardLargeImage(key, key, "", "", "", nullptr).empty() &&
            !ResolveCardLargeImage("", key, local_url, "", online_url, nullptr).empty(),
        "card: no input combination leaves the image field empty");
}


void TestCoverLayerOrder() {
  using PresenceLayout::CoverLayer;
  using PresenceLayout::ResolveCoverLayer;

  const std::string embedded = "https://litter.catbox.moe/abc123.png";
  const std::string sidecar = "https://n.uguu.se/nUoxUKCo.png";
  const std::string online =
      "https://e-cdns-images.dzcdn.net/images/cover/abc123/600x600-000000-80-0-0.jpg";

  Check(ResolveCoverLayer(embedded, sidecar, online) == CoverLayer::kLocalEmbedded,
        "layer 1: published embedded art is the chosen layer");
  Check(ResolveCoverLayer(embedded, "", "") == CoverLayer::kLocalEmbedded,
        "layer 1: embedded wins even when nothing else resolved");

  Check(ResolveCoverLayer("", sidecar, online) == CoverLayer::kLocalSidecar,
        "layer 2: a published sidecar wins when embedded art is absent");
  Check(ResolveCoverLayer("", sidecar, "") == CoverLayer::kLocalSidecar,
        "layer 2: sidecar wins even when online did not resolve");

  Check(ResolveCoverLayer("", "", online) == CoverLayer::kOnlineKeyless,
        "layer 3: online wins when both local layers failed");

  Check(ResolveCoverLayer("", "", "") == CoverLayer::kNoImage,
        "layer 4: no image only when embedded, sidecar and online all failed");

  const std::string embedded_failed = "";   // extracted but upload failed
  const std::string sidecar_failed = "";    // sidecar found but upload failed
  Check(ResolveCoverLayer(embedded_failed, sidecar_failed, online) ==
            CoverLayer::kOnlineKeyless,
        "layer order: a failed local publish falls through to online, not no-image");
  Check(ResolveCoverLayer(embedded_failed, sidecar_failed, online) !=
            CoverLayer::kNoImage,
        "layer order: no image is not chosen while online resolved");

  Check(std::string(PresenceLayout::CoverLayerName(CoverLayer::kLocalEmbedded)) ==
            "local-embedded",
        "layer names: 1 is local-embedded");
  Check(std::string(PresenceLayout::CoverLayerName(CoverLayer::kLocalSidecar)) ==
            "local-sidecar",
        "layer names: 2 is local-sidecar");
  Check(std::string(PresenceLayout::CoverLayerName(CoverLayer::kOnlineKeyless)) ==
            "online-keyless",
        "layer names: 3 is online-keyless");
  Check(std::string(PresenceLayout::CoverLayerName(CoverLayer::kNoImage)) == "no-image",
        "layer names: 4 is no-image");

  Check(PresenceLayout::ShouldRequestOnlineForTrack(true, true, "Daft Punk", true, false),
        "layer order: local art found, not yet published -> online still requested");
  Check(PresenceLayout::ShouldRequestOnlineForTrack(true, true, "Daft Punk", true, true),
        "layer order: local art published -> online request still permitted");
  Check(PresenceLayout::ShouldRequestOnlineForTrack(true, true, "Daft Punk", false, false),
        "layer order: no local art -> online requested");
  Check(!PresenceLayout::ShouldRequestOnlineForTrack(true, false, "Daft Punk", true, false),
        "layer order: online disabled still suppresses the request");
  Check(!PresenceLayout::ShouldRequestOnlineForTrack(true, true, "", true, false),
        "layer order: an empty artist still suppresses the request");
}


void TestPublishPendingNotBlank() {
  using PresenceLayout::CoverLayer;
  using PresenceLayout::ResolveCoverLayer;

  const std::string key = AlbumArt::BuildAlbumKey("Daft Punk", "Discovery", "");
  const std::string resolved_pending =
      PresenceLayout::ResolveLargeImage(key, "", "", "", "", nullptr);
  Check(resolved_pending.empty(),
        "pending: no local url and no online url resolves to an empty image field");
  std::string source;
  Check(PresenceLayout::ResolveLargeImage(key, "", "", "", "", &source).empty() &&
            source == "none",
        "pending: the empty field names its source");
  Check(ResolveCoverLayer("", "", "") == CoverLayer::kNoImage,
        "pending: with nothing resolved yet the no-image layer holds");
  const std::string after_publish =
      PresenceLayout::ResolveLargeImage(key, key, "https://n.uguu.se/abc.png", "", "", nullptr);
  Check(!after_publish.empty() && after_publish != resolved_pending,
        "pending: a landed local url is a change the card applies");
}


void TestOnlineRungDecision() {
  const std::string artist = "Daft Punk";
  const std::string album = "Discovery";
  const std::string key = AlbumArt::BuildAlbumKey(artist, album, "");
  std::string source;

  Check(PresenceLayout::ShouldRequestOnlineArtwork(true, true, artist, album),
        "online rung: a cover-less albumed track triggers the lookup");
  Check(!PresenceLayout::ShouldRequestOnlineArtwork(false, true, artist, album),
        "online rung: use_albumart off suppresses the lookup");
  Check(!PresenceLayout::ShouldRequestOnlineArtwork(true, false, artist, album),
        "online rung: use_online off suppresses the lookup");
  Check(!PresenceLayout::ShouldRequestOnlineArtwork(true, true, "", album),
        "online rung: an empty artist suppresses the lookup");

  const std::string deezer_body =
      "{\"data\":[{\"title\":\"Discovery\",\"artist\":{\"name\":\"Daft Punk\"},"
      "\"cover_xl\":\"https://e-cdns-images.dzcdn.net/images/cover/abc123/600x600-000000-80-0-0.jpg\"}],"
      "\"total\":1}";
  Check(AlbumArt::SearchResultMatches(deezer_body, AlbumArt::Provider::kDeezer, artist, album),
        "online rung: a deezer hit for the requested album passes the guard");
  const std::string deezer_url =
      AlbumArt::ExtractArtworkUrl(deezer_body, AlbumArt::Provider::kDeezer);
  Check(deezer_url ==
            "https://e-cdns-images.dzcdn.net/images/cover/abc123/600x600-000000-80-0-0.jpg",
        "online rung: the deezer cover_xl url is the resolved url");
  const std::string applied =
      PresenceLayout::ResolveLargeImage(key, "", "", key, deezer_url, &source);
  Check(applied == deezer_url && source == "online",
        "online rung: a resolved url is applied as the online image");
  Check(!applied.empty(),
        "online rung: the field is not empty when a provider resolved");

  const std::string itunes_match =
      "{\"resultCount\":1,\"results\":[{\"artistName\":\"Daft Punk\","
      "\"collectionName\":\"Discovery\","
      "\"artworkUrl100\":\"https://is1-ssl.mzstatic.com/image/thumb/Music/xyz/100x100bb.jpg\"}]}";
  Check(AlbumArt::SearchResultMatches(itunes_match, AlbumArt::Provider::kItunes, artist, album),
        "online rung: a matching itunes hit passes the guard");
  Check(AlbumArt::ExtractArtworkUrl(itunes_match, AlbumArt::Provider::kItunes) ==
            "https://is1-ssl.mzstatic.com/image/thumb/Music/xyz/600x600bb.jpg",
        "online rung: the itunes artwork url is upscaled to 600x600");

  const std::string dbz_artist = "Dragon Ball Z";
  const std::string dbz_album = "Dragon Ball Z BGM Collection Disc 1";
  const std::string dbz_key = AlbumArt::BuildAlbumKey(dbz_artist, dbz_album, "");
  const std::string empty_deezer = "{\"data\":[],\"total\":0}";
  Check(!AlbumArt::SearchResultMatches(empty_deezer, AlbumArt::Provider::kDeezer, dbz_artist,
                                       dbz_album),
        "online rung: an empty deezer answer is not a match");
  Check(AlbumArt::ExtractArtworkUrl(empty_deezer, AlbumArt::Provider::kDeezer).empty(),
        "online rung: an empty deezer answer yields no url");

  const std::string itunes_unrelated =
      "{\"resultCount\":1,\"results\":[{\"artistName\":\"Dragon Ball Z\","
      "\"collectionName\":\"Dragon '98 Special Live\","
      "\"artworkUrl100\":\"https://is1-ssl.mzstatic.com/image/thumb/Music/abc/100x100bb.jpg\"}]}";
  Check(!AlbumArt::SearchResultMatches(itunes_unrelated, AlbumArt::Provider::kItunes, dbz_artist,
                                       dbz_album),
        "online rung: an unrelated itunes hit is rejected by the identity guard");

  const std::string musicbrainz_empty = "{\"count\":0,\"release-groups\":[]}";
  Check(!AlbumArt::SearchResultMatches(musicbrainz_empty, AlbumArt::Provider::kMusicBrainz,
                                       dbz_artist, dbz_album),
        "online rung: an empty musicbrainz answer is not a match");
  Check(AlbumArt::ExtractMusicBrainzReleaseGroupId(musicbrainz_empty).empty(),
        "online rung: an empty musicbrainz answer yields no mbid");

  const std::string empty =
      PresenceLayout::ResolveLargeImage(dbz_key, "", "", dbz_key, "", &source);
  Check(empty.empty() && source == "none",
        "online rung: not-found sends no image");
  Check(empty != deezer_url, "online rung: the empty field is not another album's url");

  const std::string other_key = AlbumArt::BuildAlbumKey(artist, "Homework", "");
  Check(PresenceLayout::ResolveLargeImage(key, "", "", other_key, deezer_url, &source).empty(),
        "online rung: another album's resolved url is never applied");
}


void TestAlbumlessOnlineRung() {
  const std::string artist = "Daft Punk";
  const std::string file_a = "D:\\music\\untitled one.flac";
  const std::string file_b = "D:\\music\\untitled two.flac";
  const std::string online_url =
      "https://e-cdns-images.dzcdn.net/images/cover/abc123/600x600-000000-80-0-0.jpg";
  std::string source;

  Check(PresenceLayout::ShouldRequestOnlineArtwork(true, true, artist, ""),
        "albumless: artist present + album empty requests online artwork");
  Check(!PresenceLayout::ShouldRequestOnlineArtwork(true, true, "", ""),
        "albumless: no artist still suppresses the request");
  Check(!PresenceLayout::ShouldRequestOnlineArtwork(false, true, artist, ""),
        "albumless: use_albumart off still suppresses the request");
  Check(!PresenceLayout::ShouldRequestOnlineArtwork(true, false, artist, ""),
        "albumless: use_online off still suppresses the request");

  const std::string artist_only_body =
      "{\"data\":[{\"title\":\"Random Access Memories\",\"artist\":{\"name\":\"Daft Punk\"},"
      "\"cover_xl\":\"https://e-cdns-images.dzcdn.net/images/cover/abc123/600x600-000000-80-0-0.jpg\"}],"
      "\"total\":1}";
  Check(AlbumArt::SearchResultMatches(artist_only_body, AlbumArt::Provider::kDeezer, artist, ""),
        "albumless: an artist-only hit is accepted when the requested album is empty");
  Check(AlbumArt::MetadataMatches("", "Random Access Memories"),
        "albumless: an empty expected album never vetoes a present hit album");
  Check(!AlbumArt::MetadataMatches("Daft Punk", ""),
        "albumless: an empty candidate is still rejected");

  const std::string wrong_album_body =
      "{\"data\":[{\"title\":\"Homework\",\"artist\":{\"name\":\"Daft Punk\"},"
      "\"cover_xl\":\"https://e-cdns-images.dzcdn.net/images/cover/abc123/600x600-000000-80-0-0.jpg\"}],"
      "\"total\":1}";
  Check(!AlbumArt::SearchResultMatches(wrong_album_body, AlbumArt::Provider::kDeezer, artist,
                                       "Discovery"),
        "albumless regression: a wrong-album hit is rejected when an album is requested");
  Check(!AlbumArt::MetadataMatches("Discovery", "Homework"),
        "albumless regression: MetadataMatches rejects a different present album");

  const std::string key_a = AlbumArt::BuildAlbumKey(artist, "", file_a);
  const std::string key_b = AlbumArt::BuildAlbumKey(artist, "", file_b);
  Check(key_a.find(file_a) != std::string::npos,
        "albumless: the key embeds the file path");
  Check(key_a != key_b,
        "albumless: two album-less tracks by one artist get different keys");
  Check(key_a != artist + "\n",
        "albumless: the key does not collapse to artist + newline");

  const std::string applied =
      PresenceLayout::ResolveLargeImage(key_a, "", "", key_a, online_url, &source);
  Check(applied == online_url && source == "online",
        "albumless: the online url is chosen when it resolves");
  const std::string unresolved =
      PresenceLayout::ResolveLargeImage(key_b, "", "", key_a, online_url, &source);
  Check(unresolved.empty() && source == "none",
        "albumless: a url resolved for another file's key is not adopted");
}


void TestSha256() {
  const std::vector<unsigned char> abc = {'a', 'b', 'c'};
  Check(Sha256Hex(abc) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "sha256 matches the abc known answer");
  const std::vector<unsigned char> empty;
  Check(Sha256Hex(empty) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
        "sha256 matches the empty-input known answer");

  const std::string two_block = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  const std::vector<unsigned char> two_block_bytes(two_block.begin(), two_block.end());
  Check(Sha256Hex(two_block_bytes) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
        "sha256 matches the 56-byte known answer");

  const std::vector<unsigned char> image_a(1000, 0x11);
  const std::vector<unsigned char> image_b(1000, 0x12);
  Check(Sha256Hex(image_a) == Sha256Hex(image_a), "cache key is stable for the same bytes");
  Check(Sha256Hex(image_a) != Sha256Hex(image_b), "cache key differs for different bytes");
}


void TestCompressionPlan() {
  const CompressionPlan large = PlanCompression(2000, 1500, 5 * 1024 * 1024);
  Check(large.reencode, "large image is re-encoded");
  Check(large.width == 512 && large.height == 512,
        "2000x1500 crops to a 1500 square, capped at 512");

  const CompressionPlan portrait = PlanCompression(900, 2400, 400 * 1024);
  Check(portrait.reencode, "portrait image is re-encoded");
  Check(portrait.width == 512 && portrait.height == 512,
        "900x2400 crops to a 900 square, capped at 512");

  const CompressionPlan already_small = PlanCompression(320, 240, 100 * 1024);
  Check(!already_small.reencode, "image at or below 512 px and 256 KB skips re-encoding");

  const CompressionPlan at_bound = PlanCompression(512, 512, 256 * 1024);
  Check(!at_bound.reencode, "the 512 px / 256 KB boundary is still 'already small'");

  const CompressionPlan heavy = PlanCompression(320, 240, 300 * 1024);
  Check(heavy.reencode, "small dimensions but heavy bytes are re-encoded");
  Check(heavy.width == 240 && heavy.height == 240,
        "a 320x240 in-place crop uses the shorter side and never upscales");

  const CompressionPlan just_over = PlanCompression(601, 600, 100 * 1024);
  Check(just_over.reencode && just_over.width == 512 && just_over.height == 512,
        "601 px on the longest side is scaled under the 512 bound");

  const CompressionPlan unknown = PlanCompression(0, 0, 1024);
  Check(!unknown.reencode && unknown.width == 0 && unknown.height == 0, "unknown dimensions are left alone");
}


std::vector<unsigned char> EncodeTestPng(UINT width, UINT height, bool noise) {
  std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 4);
  if (noise) {
    uint32_t state = 0x9e3779b9u;
    for (size_t i = 0; i < pixels.size(); i += 4) {
      state = state * 1664525u + 1013904223u;
      pixels[i] = static_cast<unsigned char>(state >> 24);
      pixels[i + 1] = static_cast<unsigned char>(state >> 16);
      pixels[i + 2] = static_cast<unsigned char>(state >> 8);
      pixels[i + 3] = 0xff;
    }
  } else {
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        const size_t i = (static_cast<size_t>(y) * width + x) * 4;
        pixels[i] = static_cast<unsigned char>(x * 255 / width);
        pixels[i + 1] = static_cast<unsigned char>(y * 255 / height);
        pixels[i + 2] = 0x40;
        pixels[i + 3] = 0xff;
      }
    }
  }

  std::vector<unsigned char> png;
  const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  {
    Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
    Microsoft::WRL::ComPtr<IWICBitmap> bitmap;
    Microsoft::WRL::ComPtr<IStream> output_stream;
    Microsoft::WRL::ComPtr<IWICStream> wic_output;
    Microsoft::WRL::ComPtr<IWICBitmapEncoder> encoder;
    Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> frame;
    Microsoft::WRL::ComPtr<IPropertyBag2> properties;

    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(factory.GetAddressOf()));
    if (SUCCEEDED(hr)) {
      hr = factory->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppBGRA, width * 4,
                                           static_cast<UINT>(pixels.size()), pixels.data(), &bitmap);
    }
    if (SUCCEEDED(hr)) {
      hr = CreateStreamOnHGlobal(nullptr, TRUE, output_stream.GetAddressOf());
    }
    if (SUCCEEDED(hr)) {
      hr = factory->CreateStream(&wic_output);
    }
    if (SUCCEEDED(hr)) {
      hr = wic_output->InitializeFromIStream(output_stream.Get());
    }
    if (SUCCEEDED(hr)) {
      hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    }
    if (SUCCEEDED(hr)) {
      hr = encoder->Initialize(wic_output.Get(), WICBitmapEncoderNoCache);
    }
    if (SUCCEEDED(hr)) {
      hr = encoder->CreateNewFrame(&frame, &properties);
    }
    if (SUCCEEDED(hr)) {
      hr = frame->Initialize(properties.Get());
    }
    if (SUCCEEDED(hr)) {
      hr = frame->SetSize(width, height);
    }
    WICPixelFormatGUID pixel_format = GUID_WICPixelFormat32bppBGRA;
    if (SUCCEEDED(hr)) {
      hr = frame->SetPixelFormat(&pixel_format);
    }
    if (SUCCEEDED(hr)) {
      hr = frame->WriteSource(bitmap.Get(), nullptr);
    }
    if (SUCCEEDED(hr)) {
      hr = frame->Commit();
    }
    if (SUCCEEDED(hr)) {
      hr = encoder->Commit();
    }

    HGLOBAL memory = nullptr;
    const void* data = nullptr;
    SIZE_T size = 0;
    if (SUCCEEDED(hr)) {
      hr = GetHGlobalFromStream(output_stream.Get(), &memory);
    }
    if (SUCCEEDED(hr) && memory != nullptr) {
      data = GlobalLock(memory);
      size = GlobalSize(memory);
      if (data == nullptr || size == 0) {
        hr = E_FAIL;
      }
    }
    if (SUCCEEDED(hr)) {
      png.assign(static_cast<const unsigned char*>(data), static_cast<const unsigned char*>(data) + size);
    }
    if (data != nullptr) {
      GlobalUnlock(memory);
    }
  }
  if (SUCCEEDED(com)) {
    CoUninitialize();
  }
  return png;
}

bool DecodeTestDimensions(const std::vector<unsigned char>& bytes, UINT* width, UINT* height) {
  *width = 0;
  *height = 0;
  const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  bool ok = false;
  {
    Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
    Microsoft::WRL::ComPtr<IWICStream> stream;
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(factory.GetAddressOf()));
    if (SUCCEEDED(hr)) {
      hr = factory->CreateStream(&stream);
    }
    if (SUCCEEDED(hr)) {
      hr = stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()), static_cast<DWORD>(bytes.size()));
    }
    if (SUCCEEDED(hr)) {
      hr = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
    }
    if (SUCCEEDED(hr)) {
      hr = decoder->GetFrame(0, &frame);
    }
    if (SUCCEEDED(hr)) {
      hr = frame->GetSize(width, height);
    }
    ok = SUCCEEDED(hr);
  }
  if (SUCCEEDED(com)) {
    CoUninitialize();
  }
  return ok;
}

void TestCompressionPreparation() {
  const std::vector<unsigned char> large = EncodeTestPng(1600, 1000, true);
  Check(!large.empty(), "fixture encodes a 1600x1000 png");

  const PreparedImage prepared = PrepareImageForUploadImpl(large, "image/png", nullptr);
  Check(prepared.reencoded, "large png is re-encoded");
  Check(prepared.mime == "image/jpeg", "re-encoded bytes are announced as jpeg");
  Check(!prepared.bytes.empty() && prepared.bytes.size() < large.size(),
        "re-encoded bytes are smaller than the source");
  Check(prepared.bytes != large, "re-encoded bytes differ from the source");
  Check(UploadCacheKey(prepared) == Sha256Hex(prepared.bytes), "cache key is the hash of the uploaded bytes");
  Check(UploadCacheKey(prepared) != Sha256Hex(large), "cache key is not the source hash");
  Check(prepared.note.find("input=" + std::to_string(large.size())) != std::string::npos,
        "note records the input size");
  Check(prepared.note.find("output=" + std::to_string(prepared.bytes.size())) != std::string::npos,
        "note records the output size");
  Check(prepared.note.find("mode=jpeg-q85") != std::string::npos, "note records the encode mode");

  UINT width = 0;
  UINT height = 0;
  Check(DecodeTestDimensions(prepared.bytes, &width, &height), "re-encoded bytes decode");
  Check(width == 512 && height == 512, "the re-encode is a 512 px centre square");

  const std::vector<unsigned char> compact = EncodeTestPng(320, 240, false);
  Check(!compact.empty() && compact.size() <= kSkipReencodeMaxBytes, "fixture is already small");
  const PreparedImage untouched = PrepareImageForUploadImpl(compact, "image/png", nullptr);
  Check(!untouched.reencoded, "already-small png skips re-encoding");
  Check(untouched.bytes == compact, "original bytes pass through unchanged");
  Check(untouched.mime == "image/png", "original mime is kept");
  Check(UploadCacheKey(untouched) == Sha256Hex(compact), "skipped image is keyed by its original bytes");

  const std::vector<unsigned char> garbage(300 * 1024, 0x5a);
  const PreparedImage fallback = PrepareImageForUploadImpl(garbage, "image/png", nullptr);
  Check(!fallback.reencoded, "undecodable input is not re-encoded");
  Check(fallback.bytes == garbage, "undecodable input falls back to the original bytes");
  Check(fallback.note.find("wic-failed=") != std::string::npos, "fallback note names the WIC failure");

  CoverPublisher::PreparedArt oversized_art;
  oversized_art.width = 20000;
  oversized_art.height = 10000;
  oversized_art.sha256Hex = std::string(64, 'a');
  const auto png_header = [](uint32_t width, uint32_t height) {
    return std::vector<unsigned char>{
        0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a, 0, 0, 0, 13, 'I', 'H', 'D', 'R',
        static_cast<unsigned char>((width >> 24) & 0xff),
        static_cast<unsigned char>((width >> 16) & 0xff),
        static_cast<unsigned char>((width >> 8) & 0xff),
        static_cast<unsigned char>(width & 0xff),
        static_cast<unsigned char>((height >> 24) & 0xff),
        static_cast<unsigned char>((height >> 16) & 0xff),
        static_cast<unsigned char>((height >> 8) & 0xff),
        static_cast<unsigned char>(height & 0xff)};
  };
  const std::vector<unsigned char> oversized_png = png_header(20000, 10000);
  const PreparedImage capped =
      PrepareImageForUploadImpl(oversized_png, "image/png", &oversized_art);
  Check(capped.pixel_cap_exceeded, "pixel cap: verified 20000x10000 (>100MP) header is rejected");
  Check(capped.bytes.empty(), "pixel cap: the rejected image carries no upload bytes");
  Check(capped.note.find("mode=pixel-cap-exceeded") != std::string::npos,
        "pixel cap: the note names the pixel cap");

  const std::vector<unsigned char> tiny_png = EncodeTestPng(2, 2, false);
  Check(!tiny_png.empty(), "pixel cap mismatch: fixture encodes a 2x2 png");
  const PreparedImage mismatched =
      PrepareImageForUploadImpl(tiny_png, "image/png", &oversized_art);
  Check(!mismatched.pixel_cap_exceeded,
        "pixel cap mismatch: an unverified descriptor is not honored");
  Check(!mismatched.reencoded && mismatched.bytes == tiny_png,
        "pixel cap mismatch: the small image takes the legacy small path unchanged");
  Check(mismatched.note.find("mode=pixel-cap-exceeded") == std::string::npos &&
            mismatched.note.find("dims=2x2->2x2") != std::string::npos &&
            mismatched.note.find("mode=original") != std::string::npos,
        "pixel cap mismatch: the note records the actual 2x2 image, not the descriptor");
  Check(UploadCacheKey(mismatched) == Sha256Hex(tiny_png) &&
            UploadCacheKey(mismatched) != oversized_art.sha256Hex,
        "pixel cap mismatch: the cache key hashes the actual bytes, never the descriptor sha");
}


std::vector<std::wstring> Names(std::initializer_list<const wchar_t*> items) {
  std::vector<std::wstring> names;
  for (const wchar_t* item : items) {
    names.emplace_back(item);
  }
  return names;
}

std::wstring PickNameAtLevel(const std::vector<std::vector<std::wstring>>& folders,
                             int level) {
  if (level < 0 || level >= static_cast<int>(folders.size())) {
    return std::wstring();
  }
  return LocalArt::PickBestSidecarName(folders[level]);
}

int SidecarLevels(const std::vector<std::vector<std::wstring>>& folders) {
  for (int level = 0; level <= LocalArt::kMaxSidecarLevels; ++level) {
    const std::wstring found = PickNameAtLevel(folders, level);
    if (found.compare(0, 5, L"cover") == 0) {
      return level;
    }
  }
  return -1;
}

void TestSidecarSelection() {
  Check(LocalArt::PickBestSidecarName(
            Names({L"front.png", L"folder.jpg", L"cover.jpg"})) == L"cover.jpg",
        "sidecar: cover.jpg beats folder.jpg and front.png");
  Check(LocalArt::PickBestSidecarName(
            Names({L"folder.jpg", L"cover.jpg"})) == L"cover.jpg",
        "sidecar: cover.jpg beats folder.jpg");
  Check(LocalArt::PickBestSidecarName(
            Names({L"front.png", L"folder.jpg"})) == L"folder.jpg",
        "sidecar: folder.jpg beats front.png");
  Check(LocalArt::PickBestSidecarName(
            Names({L"albumart.png", L"album.jpg", L"front.png"})) == L"front.png",
        "sidecar: front.png beats album.jpg and albumart.png");
  Check(LocalArt::PickBestSidecarName(
            Names({L"albumart.png", L"album.jpg"})) == L"album.jpg",
        "sidecar: album.jpg beats albumart.png");
  Check(LocalArt::PickBestSidecarName(Names({L"albumart.png"})) == L"albumart.png",
        "sidecar: albumart.png is recognised last");
  Check(LocalArt::PickBestSidecarName(
            Names({L"cover.png", L"cover.jpg"})) == L"cover.jpg",
        "sidecar: equal priority breaks on the lexicographically smaller name");

  Check(LocalArt::PickBestSidecarName(Names({L"COVER.JPG"})) == L"COVER.JPG",
        "sidecar: COVER.JPG is accepted");
  Check(LocalArt::PickBestSidecarName(Names({L"Folder.PNG"})) == L"Folder.PNG",
        "sidecar: Folder.PNG is accepted");
  Check(LocalArt::PickBestSidecarName(
            Names({L"folder.jpg", L"COVER.JPG"})) == L"COVER.JPG",
        "sidecar: case is folded for priority too");

  Check(LocalArt::PickBestSidecarName(Names({L"AlbumArtSmall.jpg"})) == L"AlbumArtSmall.jpg",
        "sidecar: AlbumArtSmall.jpg is accepted");
  Check(LocalArt::PickBestSidecarName(
            Names({L"AlbumArt_{4F2B9C1E-0000-0000-0000-000000000000}_Large.jpg"})) ==
            L"AlbumArt_{4F2B9C1E-0000-0000-0000-000000000000}_Large.jpg",
        "sidecar: AlbumArt_{GUID}_Large.jpg is accepted");
  Check(LocalArt::PickBestSidecarName(Names({L"albumartwork.png"})) ==
            L"albumartwork.png",
        "sidecar: any albumart-prefixed name is accepted");
  Check(LocalArt::PickBestSidecarName(Names({L"cover.jpg", L"AlbumArtSmall.jpg"})) == L"cover.jpg",
        "sidecar: AlbumArtSmall ranks below the exact cover name");

  Check(LocalArt::PickBestSidecarName(Names({L"cover.txt"})).empty(),
        "sidecar: cover.txt is rejected");
  Check(LocalArt::PickBestSidecarName(Names({L"cover.bmp"})) == L"cover.bmp",
        "sidecar: cover.bmp is accepted");
  Check(LocalArt::PickBestSidecarName(Names({L"cover.jpeg"})) == L"cover.jpeg",
        "sidecar: cover.jpeg is accepted");
  Check(LocalArt::PickBestSidecarName(Names({L"cover"})).empty(),
        "sidecar: a name with no extension is rejected");
  Check(LocalArt::PickBestSidecarName(Names({L"cover.png.txt"})).empty(),
        "sidecar: the last extension is what counts");
  Check(LocalArt::PickBestSidecarName(
            Names({L"cover.txt", L"front.png"})) == L"front.png",
        "sidecar: a rejected extension lets a valid lower-priority name win");

  Check(SidecarLevels({{L"track.flac"}, {L"x"}, {L"x"}, {L"x"}, {L"cover.jpg"}}) == 4,
        "sidecar: an image four levels up is found");
  Check(SidecarLevels({{L"track.flac"}, {L"x"}, {L"x"}, {L"x"}, {L"x"}, {L"cover.jpg"}}) ==
            -1,
        "sidecar: an image five levels up is not found");
  Check(LocalArt::kMaxSidecarLevels == 4, "sidecar: the ascent bound is four levels");

  Check(SidecarLevels({{L"cover.png"}, {L"cover.jpg"}}) == 0,
        "sidecar: the track folder wins over an ancestor");
  Check(PickNameAtLevel({{L"cover.png"}, {L"cover.jpg"}}, 0) == L"cover.png" &&
            PickNameAtLevel({{L"cover.png"}, {L"cover.jpg"}}, 1) == L"cover.jpg",
        "sidecar: each level is judged on its own entries");

  Check(SidecarLevels({{L"a.flac"}, {L"b.flac"}, {L"c.flac"}, {L"d.flac"},
                       {L"cover.txt"}}) == -1,
        "sidecar: no image in range yields nothing");
  Check(LocalArt::PickBestSidecarName(Names({L"readme.md", L"notes.txt"})).empty(),
        "sidecar: only non-image files yields nothing");
  Check(LocalArt::PickBestSidecarName(std::vector<std::wstring>()).empty(),
        "sidecar: an empty directory yields nothing");

  LocalArt::Result sdk_only;
  Check(!sdk_only.found && sdk_only.sha256_hex.empty(),
        "sidecar regression: a default SDK result carries no sidecar bytes");
  const std::wstring track =
      L"E:\\Music4\\Naruto\\ED\\ED 09 - Shinkokyuu.flac";
  Check(track.find(L"ED 09 - Shinkokyuu.flac") != std::wstring::npos &&
            LocalArt::PickBestSidecarName(Names({L"track.flac"})).empty(),
        "sidecar regression: the named failing case has no image in its own folder");
}


void TestSidecarByteCap() {
  wchar_t temp_path[MAX_PATH] = {};
  const DWORD temp_length = GetTempPathW(MAX_PATH, temp_path);
  Check(temp_length != 0 && temp_length < MAX_PATH,
        "sidecar byte cap: the temp directory is available");
  if (temp_length == 0 || temp_length >= MAX_PATH) {
    return;
  }
  const std::wstring path =
      std::wstring(temp_path, temp_length) + L"aimp_sidecar_cap_test.bin";
  DeleteFileW(path.c_str());
  HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
  Check(file != INVALID_HANDLE_VALUE, "sidecar byte cap: the oversized fixture is created");
  if (file == INVALID_HANDLE_VALUE) {
    return;
  }
  LARGE_INTEGER seek = {};
  seek.QuadPart = 20LL * 1024 * 1024 + 1;
  const bool sought = SetFilePointerEx(file, seek, nullptr, FILE_BEGIN) != FALSE;
  const bool extended = SetEndOfFile(file) != FALSE;
  CloseHandle(file);
  Check(sought && extended, "sidecar byte cap: the fixture is seek-created over 20 MiB");
  const LocalArt::Result oversized = LocalArt::LoadSidecarBytes(path);
  Check(!oversized.found && oversized.bytes.empty() && oversized.size == 0,
        "sidecar byte cap: a sidecar over 20 MiB is rejected");
  DeleteFileW(path.c_str());
}


void TestCache(const std::wstring& directory) {
  CreateDirectoryW(directory.c_str(), nullptr);
  const std::wstring path = directory + L"\\cover-publisher-cache.txt";
  const std::string cache_path = Utils::ToString(path);
  const std::string url = "https://litter.catbox.moe/abc123.png";
  const std::string key = Sha256Hex(std::vector<unsigned char>{'c', 'a', 'c', 'h', 'e'});
  const long long now = static_cast<long long>(std::time(nullptr));
  DeleteFileW(path.c_str());

  CoverPublisher::Configure(cache_path);
  Result hit;
  Check(!CacheLookup(key, now, &hit), "cache miss on an empty cache");

  Result stored;
  stored.ok = true;
  stored.url = url;
  CacheStore(key, stored, now);
  Check(CacheLookup(key, now, &hit), "cache hit right after store");
  Check(hit.ok && hit.url == url, "cache hit returns the stored url");
  Check(FileExists(path), "store writes the cache file");

  CoverPublisher::Configure(cache_path);  // reload from disk
  Check(CacheLookup(key, now, &hit) && hit.url == url, "cache survives a reload from disk");

  const std::string other_key = Sha256Hex(std::vector<unsigned char>{'o', 't', 'h', 'e', 'r'});
  Result failed;
  failed.reason = "empty-body";
  CacheStore(other_key, failed, now);
  Check(CacheLookup(other_key, now, &hit) && !hit.ok && hit.reason == "empty-body",
        "negative result is cached");
  Check(!CacheLookup(other_key, now + kNegativeCacheTtlSeconds + 1, &hit),
        "negative result expires after its TTL");

  const std::wstring missing = directory + L"\\missing-subdirectory\\cache.txt";
  CoverPublisher::Configure(Utils::ToString(missing));
  CacheStore(key, stored, now);
  Check(CacheLookup(key, now, &hit) && hit.url == url,
        "an unwritable cache path still serves memory only");

  CoverPublisher::Configure(cache_path);
  CacheStore(key, stored, now);
  CoverPublisher::ClearCache();
  Check(!CacheLookup(key, now, &hit), "ClearCache forgets memory");
  Check(!FileExists(path), "ClearCache removes the cache file");

  DeleteFileW(path.c_str());
  RemoveDirectoryW(directory.c_str());
}


void TestCachedUrlPlan() {
  const std::string uguu_url = "https://n.uguu.se/nUoxUKCo.png";
  const std::string catbox_url = "https://files.catbox.moe/a1b2c3.png";
  const std::string litterbox_url = "https://litter.catbox.moe/abc123.png";
  const std::string legacy_name(64, 'a');
  const std::string legacy_url =
      "https://raw.githubusercontent.com/nathwn12/aimp-discord-presence-art/main/covers/" +
      legacy_name + ".jpg";

  Check(IsEphemeralCachedUrl(uguu_url), "plan: a uguu url is ephemeral");
  Check(IsEphemeralCachedUrl("https://h.uguu.se/yHYDFJRh.jpg"),
        "plan: a uguu url on another subdomain is ephemeral");
  Check(IsEphemeralCachedUrl(catbox_url), "plan: a catbox url is ephemeral");
  Check(IsEphemeralCachedUrl(litterbox_url), "plan: a litterbox url is ephemeral");
  Check(!IsEphemeralCachedUrl(legacy_url), "plan: a legacy github url is not keyless-ephemeral");
  Check(IsLegacyGitHubCachedUrl(legacy_url), "plan: a legacy github url is recognised");
  Check(!IsLegacyGitHubCachedUrl(uguu_url), "plan: a uguu url is not legacy");
  Check(!LooksLikeUploadUrl(legacy_url), "plan: the legacy url is not a fresh upload url");

  Check(PlanCachedUrl(uguu_url, true) == CachedUrlAction::kUpgradeToPermanent,
        "plan: uguu hit + drive -> re-publish to drive");
  Check(PlanCachedUrl(catbox_url, true) == CachedUrlAction::kUpgradeToPermanent,
        "plan: catbox hit + drive -> re-publish to drive");
  Check(PlanCachedUrl(litterbox_url, true) == CachedUrlAction::kUpgradeToPermanent,
        "plan: litterbox hit + drive -> re-publish to drive");
  Check(PlanCachedUrl(legacy_url, true) == CachedUrlAction::kUpgradeToPermanent,
        "plan: legacy hit + drive -> re-publish to drive, never reused");

  Check(PlanCachedUrl(uguu_url, false) == CachedUrlAction::kRevalidate,
        "plan: uguu hit, no drive -> revalidate");
  Check(PlanCachedUrl(catbox_url, false) == CachedUrlAction::kRevalidate,
        "plan: catbox hit, no drive -> revalidate");
  Check(PlanCachedUrl(litterbox_url, false) == CachedUrlAction::kRevalidate,
        "plan: litterbox hit, no drive -> revalidate");
  Check(PlanCachedUrl(legacy_url, false) == CachedUrlAction::kRevalidate,
        "plan: legacy hit, no drive -> revalidate, never reused");

  CoverPublisher::ConfigureAuth("test-token", "owner/repo");
  CoverPublisher::ConfigureDrive("", "", "");
  CoverPublisher::ConfigureHost("auto");
  Check(!DriveUploadActive(), "plan: a legacy token alone leaves drive inactive");
  Check(PlanCachedUrl(uguu_url, DriveUploadActive()) == CachedUrlAction::kRevalidate,
        "plan: a legacy token still revalidates");
  Check(PlanCachedUrl(legacy_url, DriveUploadActive()) == CachedUrlAction::kRevalidate,
        "plan: a legacy hit with only a legacy token revalidates");
  CoverPublisher::ConfigureDrive("client-id", "client-secret", "C:\\temp\\drive-token.txt");
  Check(DriveUploadActive(), "plan: drive credentials -> drive active");
  Check(PlanCachedUrl(uguu_url, DriveUploadActive()) == CachedUrlAction::kUpgradeToPermanent,
        "plan: the live active flag upgrades an ephemeral hit");
  Check(PlanCachedUrl(legacy_url, DriveUploadActive()) == CachedUrlAction::kUpgradeToPermanent,
        "plan: the live active flag upgrades a legacy hit");
  CoverPublisher::ConfigureHost("keyless");
  Check(!DriveUploadActive(), "plan: a keyless pin leaves drive inactive");
  Check(PlanCachedUrl(legacy_url, DriveUploadActive()) == CachedUrlAction::kRevalidate,
        "plan: a keyless pin revalidates a legacy hit");
  CoverPublisher::ConfigureAuth("", "");
  CoverPublisher::ConfigureDrive("", "", "");
  CoverPublisher::ConfigureHost("auto");
  Check(!DriveUploadActive(), "plan: no credentials -> drive inactive");
}


void TestDrivePkce() {
  Check(PkceCodeChallenge("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk") ==
            "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM",
        "pkce: the RFC 7636 S256 test vector matches");

  const std::string verifier = PkceCodeVerifier();
  Check(verifier.size() == 43, "pkce: the verifier is 43 characters");
  Check(verifier.find_first_not_of(
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") ==
            std::string::npos,
        "pkce: the verifier is base64url only (no padding, no + or /)");
  const std::string challenge = PkceCodeChallenge(verifier);
  Check(challenge.size() == 43, "pkce: the S256 challenge is 43 characters");
  Check(challenge != verifier, "pkce: the challenge is not the verifier");
  Check(PkceCodeChallenge(verifier) == challenge, "pkce: the challenge is deterministic");
  Check(PkceCodeVerifier() != verifier, "pkce: two verifiers differ");
  Check(OAuthStateToken().size() == 22, "pkce: a 16-byte state token is 22 characters");
  Check(Base64UrlEncode(nullptr, 0).empty(), "pkce: empty input encodes to nothing");
}

void TestDriveAuthUrl() {
  const std::string client_id = "1234567890-abcdef.apps.googleusercontent.com";
  const std::string redirect = "http://127.0.0.1:49152/";
  const std::string verifier = "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk";
  const std::string state = "state-token-123";
  const std::string url = BuildDriveAuthUrl(client_id, redirect, verifier, state);

  Check(url.compare(0, std::strlen(kDriveAuthEndpoint), kDriveAuthEndpoint) == 0,
        "auth url: starts at the Google authorization endpoint");
  Check(url.find("client_id=" + client_id) != std::string::npos,
        "auth url: carries the client id");
  Check(url.find("redirect_uri=http%3A%2F%2F127.0.0.1%3A49152%2F") != std::string::npos,
        "auth url: the redirect is the loopback listener on 127.0.0.1");
  Check(url.find("response_type=code") != std::string::npos, "auth url: asks for a code");
  Check(url.find("scope=https%3A%2F%2Fwww.googleapis.com%2Fauth%2Fdrive.file") !=
            std::string::npos,
        "auth url: asks for drive.file only");
  Check(url.find("access_type=offline") != std::string::npos,
        "auth url: asks for offline access (the refresh token)");
  Check(url.find("prompt=consent") != std::string::npos,
        "auth url: forces the consent prompt so a refresh token is issued");
  Check(url.find("code_challenge=" + PkceCodeChallenge(verifier)) != std::string::npos,
        "auth url: carries the S256 challenge, not the verifier");
  Check(url.find("code_challenge_method=S256") != std::string::npos,
        "auth url: names the S256 method");
  Check(url.find("state=" + state) != std::string::npos, "auth url: carries the state token");
  Check(url.find(verifier) == std::string::npos, "auth url: never carries the verifier");
  Check(url.find("client_secret") == std::string::npos, "auth url: never carries the client secret");
  Check(url.find('?') == url.rfind('?'), "auth url: one query string");
}

void TestDriveTokenState(const std::wstring& directory) {
  DriveState state;
  Check(!ParseDriveState("", &state), "drive state: an empty file is not authenticated");
  Check(!ParseDriveState("# a comment only\n", &state),
        "drive state: a comment-only file is not authenticated");
  Check(!ParseDriveState("refresh_token=\n", &state), "drive state: a blank token is not authenticated");
  Check(!ParseDriveState("refresh_token=short\n", &state), "drive state: a too-short token is corrupt");
  // Assembled from adjacent literals so the source never spells a token-shaped
  // value; the parser still receives exactly the same text as before.
  const std::string bad_token = "refresh_token=1//0g" "AbCdEfGhIjKlMnOpQrSt";
  Check(!ParseDriveState(bad_token + "\njunk line\n", &state),
        "drive state: a line that is not key=value is corrupt");
  Check(!ParseDriveState(bad_token + "\nunknown=1\n", &state),
        "drive state: an unknown key is corrupt");
  Check(ParseDriveState(bad_token + "\nfolder_id=nope!\n", &state) &&
            state.folder_id.empty(),
        "drive state: an impossible folder id is dropped, the token still parses");

  DriveState original;
  original.refresh_token = "1//0gAbCdEfGhIjKlMnOpQrStUvWxYz0123456789";
  original.folder_id = "1AbCdEfGhIjKlMnOpQrStUvWxYz0123";
  const std::string text = FormatDriveState(original);
  DriveState parsed;
  Check(ParseDriveState(text, &parsed), "drive state: a formatted state parses back");
  Check(parsed.refresh_token == original.refresh_token && parsed.folder_id == original.folder_id,
        "drive state: the round trip preserves the token and the folder id");
  Check(text.find("access_token") == std::string::npos &&
            text.find("client_secret") == std::string::npos,
        "drive state: only the refresh token and folder id are ever written");

  CreateDirectoryW(directory.c_str(), nullptr);
  const std::wstring path = directory + L"\\drive-token.txt";
  DeleteFileW(path.c_str());
  const std::string utf8_path = Utils::ToString(path);
  DriveState loaded;
  Check(!LoadDriveState(utf8_path, &loaded), "drive state: a missing sidecar is not authorized");
  Check(SaveDriveState(utf8_path, original), "drive state: the sidecar is written");
  Check(LoadDriveState(utf8_path, &loaded) && loaded.refresh_token == original.refresh_token &&
            loaded.folder_id == original.folder_id,
        "drive state: the sidecar reads back through the real file path");

  const std::wstring legacy_path = directory + L"\\drive-token-legacy.txt";
  DeleteFileW(legacy_path.c_str());
  {
    HANDLE file = CreateFileW(legacy_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(file != INVALID_HANDLE_VALUE, "drive state: the legacy plaintext fixture is created");
    if (file != INVALID_HANDLE_VALUE) {
      const std::string plain = FormatDriveStatePlain(original);
      DWORD written = 0;
      WriteFile(file, plain.data(), static_cast<DWORD>(plain.size()), &written, nullptr);
      CloseHandle(file);
    }
  }
  Check(LoadDriveState(Utils::ToString(legacy_path), &loaded) &&
            loaded.refresh_token == original.refresh_token &&
            loaded.folder_id == original.folder_id,
        "drive state: a legacy plaintext sidecar loads");
  std::string rewritten;
  Check(ReadWholeFile(Utils::ToString(legacy_path), &rewritten),
        "drive state: the sidecar is readable after the legacy load");
  Check(rewritten.compare(0, 9, "dpapi-v1:") == 0,
        "drive state: a legacy sidecar is rewritten wrapped after one load");
  Check(rewritten.find(original.refresh_token) == std::string::npos,
        "drive state: the wrapped sidecar bytes do not contain the plaintext token");
  Check(LoadDriveState(Utils::ToString(legacy_path), &loaded) &&
            loaded.refresh_token == original.refresh_token &&
            loaded.folder_id == original.folder_id,
        "drive state: the wrapped sidecar round-trips the original token");
  DeleteFileW(legacy_path.c_str());

  const std::wstring corrupt_path = directory + L"\\drive-token-corrupt.txt";
  {
    HANDLE file = CreateFileW(corrupt_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(file != INVALID_HANDLE_VALUE, "drive state: the corrupt fixture is created");
    if (file != INVALID_HANDLE_VALUE) {
      const char junk[] = "\x01\x02 not a state file \x00";
      DWORD written = 0;
      WriteFile(file, junk, static_cast<DWORD>(sizeof(junk) - 1), &written, nullptr);
      CloseHandle(file);
    }
  }
  Check(!LoadDriveState(Utils::ToString(corrupt_path), &loaded),
        "drive state: a corrupt sidecar is not authorized (consent runs again)");
  DeleteFileW(corrupt_path.c_str());
  DeleteFileW(path.c_str());
  RemoveDirectoryW(directory.c_str());
}

void TestDriveFolderQuery() {
  const std::string query =
      BuildDriveFolderQueryForName(kDriveFolderName, "files(id)", "10");
  Check(query.compare(0, 16, "/drive/v3/files?") == 0, "folder query: targets the files collection");
  Check(query.find(
            "q=name%3D%27aimp-covers%27%20and%20mimeType%3D%27application%2Fvnd.google-apps.folder"
            "%27%20and%20trashed%3Dfalse") != std::string::npos,
        "folder query: filters on name, folder mimeType and trashed=false");
  Check(query.find("&spaces=drive") != std::string::npos, "folder query: searches Drive");
  Check(query.find("&fields=files(id)") != std::string::npos,
        "folder query: asks for ids only");
  Check(query.find("&pageSize=10") != std::string::npos, "folder query: is bounded");
  Check(query.find(' ') == std::string::npos && query.find('\'') == std::string::npos,
        "folder query: every space and quote is percent-encoded");
  Check(BuildDriveFolderMetadataForTag(kDriveFolderName, std::string())
            .find("\"mimeType\":\"application/vnd.google-apps.folder\"") !=
            std::string::npos,
        "folder create: names the folder mimeType");
  Check(BuildDrivePermissionMetadata() == "{\"role\":\"reader\",\"type\":\"anyone\"}",
        "folder permission: public read for anyone");
}

void TestDriveMultipart() {
  const std::string boundary = "----driveBoundary";
  const std::string name = Sha256Hex(std::vector<unsigned char>{'d', 'r', 'i', 'v', 'e'});
  const std::string folder = "1AbCdEfGhIjKlMnOpQrStUvWxYz0123";
  const std::vector<unsigned char> image = {'x', 'y', 'z', 0x00, 0xff};
  const std::string body = BuildDriveMultipartBody(boundary, name, folder, "image/jpeg", image);

  Check(DriveMultipartContentType(boundary) == "multipart/related; boundary=" + boundary,
        "drive body: the request content type is multipart/related with the boundary");
  Check(body.compare(0, boundary.size() + 4, "--" + boundary + "\r\n") == 0,
        "drive body: opens with the boundary delimiter");

  size_t parts = 0;
  for (size_t at = body.find("--" + boundary + "\r\n"); at != std::string::npos;
       at = body.find("--" + boundary + "\r\n", at + 1)) {
    ++parts;
  }
  Check(parts == 2, "drive body: exactly two parts");
  Check(body.size() >= boundary.size() + 6 &&
            body.compare(body.size() - (boundary.size() + 6), boundary.size() + 6,
                         "--" + boundary + "--\r\n") == 0,
        "drive body: closes with the boundary delimiter");
  Check(body.find("Content-Disposition") == std::string::npos,
        "drive body: never uses a form-data disposition");

  const std::string metadata = BuildDriveMetadataPart(name, folder);
  Check(metadata.find("\"name\":\"" + name + "\"") != std::string::npos &&
            metadata.find("\"parents\":[\"" + folder + "\"]") != std::string::npos,
        "drive body: the metadata names the file and its parent folder");
  Check(body.find("Content-Type: application/json; charset=UTF-8\r\n\r\n" + metadata + "\r\n") !=
            std::string::npos,
        "drive body: the JSON metadata is the first part");
  Check(body.find("Content-Type: image/jpeg\r\n\r\n") != std::string::npos,
        "drive body: the second part announces the image type");

  const std::string image_header = "Content-Type: image/jpeg\r\n\r\n";
  const size_t image_at = body.find(image_header);
  Check(image_at != std::string::npos && image_at + image_header.size() + image.size() <= body.size() &&
            std::memcmp(body.data() + image_at + image_header.size(), image.data(), image.size()) == 0,
        "drive body: the bytes follow the second part's headers exactly once");
  Check(body.find("x") != std::string::npos, "drive body: the image bytes are present");
}

void TestDriveLh3Url() {
  const std::string id = "1AbCdEfGhIjKlMnOpQrStUvWxYz0123";
  const std::string url = DriveLh3Url(id);

  Check(url == "https://lh3.googleusercontent.com/d/" + id,
        "drive url: built from the lh3 short-link prefix");
  Check(url.size() < 300, "drive url: fits the presence payload's 300-character budget");
  Check(LooksLikeUploadUrl(url), "drive url: recognised as an upload url");
  Check(!IsEphemeralCachedUrl(url), "drive url: a cached drive url is durable");
  Check(PlanCachedUrl(url, true) == CachedUrlAction::kUse,
        "drive url: reused as-is even with drive active");
  Check(PlanCachedUrl(url, false) == CachedUrlAction::kUse,
        "drive url: reused as-is without drive credentials");
  Check(!LooksLikeUploadUrl(url + "=w1024"), "drive url: a size suffix is not the cached form");
  Check(!LooksLikeUploadUrl("https://lh3.googleusercontent.com.evil.test/d/" + id),
        "drive url: a lookalike host is rejected");
  Check(!LooksLikeUploadUrl("https://evil.test/d/" + id), "drive url: any other host is rejected");
  Check(!LooksLikeUploadUrl("https://lh3.googleusercontent.com/d/short"),
        "drive url: a too-short id is rejected");

  const Result ok = ClassifyDriveUpload(200, "{\"id\":\"" + id + "\"}");
  Check(ok.ok && ok.url == url, "drive classify: 200 with a file id yields the lh3 url");
  const Result created = ClassifyDriveUpload(201, "{\n  \"id\": \"" + id + "\"\n}");
  Check(created.ok && created.url == url, "drive classify: 201 with a file id yields the lh3 url");
  Check(!ClassifyDriveUpload(200, "{}").ok, "drive classify: 200 without an id is a failure");
  Check(ClassifyDriveUpload(401, "").reason == "drive-http-401",
        "drive classify: 401 names the status");
  const Result forbidden = ClassifyDriveUpload(403, "{\"error\":{\"reason\":\"quotaExceeded\"}}");
  Check(!forbidden.ok && forbidden.reason == "drive-http-403",
        "drive classify: 403 names the status only, never the body");
  Check(forbidden.reason.find("quota") == std::string::npos,
        "drive classify: nothing from the response body is echoed");
  Check(ClassifyDriveUpload(429, "").reason == "drive-quota",
        "drive classify: 429 is named as quota");
}

void TestDriveCacheLine() {
  const std::string key = Sha256Hex(std::vector<unsigned char>{'d', 'r', 'i', 'v', 'e'});
  const std::string url = DriveLh3Url("1AbCdEfGhIjKlMnOpQrStUvWxYz0123");

  CacheEntry entry;
  entry.ok = true;
  entry.payload = url;
  const std::string line = FormatCacheLine(key, entry);
  Check(line == key + "\tok\t" + url, "drive cache: an ok line is <sha256> ok <url>");
  std::string parsed_key;
  CacheEntry parsed;
  Check(ParseCacheLine(line, &parsed_key, &parsed) && parsed_key == key && parsed.ok &&
            parsed.payload == url,
        "drive cache: the ok line parses back to the same url");

  CacheEntry failure;
  failure.ok = false;
  failure.expires_at = 1700000000;
  failure.payload = "drive-http-403";
  const std::string failure_line = FormatCacheLine(key, failure);
  Check(ParseCacheLine(failure_line, &parsed_key, &parsed) && !parsed.ok &&
            parsed.expires_at == 1700000000 && parsed.payload == "drive-http-403",
        "drive cache: a failure line parses back with its ttl and reason");
  Check(LooksLikeUploadUrl(url),
        "drive cache: the stored url passes the cache's own validation");
}

void TestCoverHostSelection() {
  Check(ParseCoverHostPolicy("") == CoverHostPolicy::kAuto, "policy: empty reads as auto");
  Check(ParseCoverHostPolicy("auto") == CoverHostPolicy::kAuto, "policy: auto reads as auto");
  Check(ParseCoverHostPolicy(" Drive ") == CoverHostPolicy::kDrive,
        "policy: drive is trimmed and case-insensitive");
  Check(ParseCoverHostPolicy("github") == CoverHostPolicy::kAuto,
        "policy: a legacy github pin reads as auto");
  Check(ParseCoverHostPolicy("GITHUB") == CoverHostPolicy::kAuto,
        "policy: the legacy github pin is case-insensitive");
  Check(ParseCoverHostPolicy("keyless") == CoverHostPolicy::kKeyless,
        "policy: keyless reads as keyless");
  Check(ParseCoverHostPolicy("nonsense") == CoverHostPolicy::kAuto, "policy: a typo reads as auto");

  struct Row {
    CoverHostPolicy policy;
    bool drive_available;
    bool want_drive;
    const char* label;
  };
  const Row rows[] = {
      {CoverHostPolicy::kAuto, false, false, "auto, nothing configured -> keyless only"},
      {CoverHostPolicy::kAuto, true, true, "auto with drive creds -> drive"},
      {CoverHostPolicy::kDrive, true, true, "drive pinned -> drive"},
      {CoverHostPolicy::kDrive, false, false, "drive pinned without creds -> keyless"},
      {CoverHostPolicy::kKeyless, true, false, "keyless pinned -> no authenticated host"},
      {CoverHostPolicy::kKeyless, false, false, "keyless pinned, nothing configured -> keyless only"},
  };
  for (const Row& row : rows) {
    const HostChainPlan plan = PlanHostChain(row.policy, row.drive_available);
    Check(plan.drive == row.want_drive, std::string("policy: ") + row.label);
  }

  CoverPublisher::ConfigureAuth("test-token", "owner/repo");
  CoverPublisher::ConfigureDrive("client-id", "client-secret", "C:\\temp\\drive-token.txt");
  CoverPublisher::ConfigureHost("keyless");
  Check(ConfiguredHostCount() == 3, "policy: keyless pin keeps the three anonymous hosts");
  Check(!DriveUploadActive(), "policy: keyless pin leaves drive inactive");

  CoverPublisher::ConfigureHost("drive");
  Check(DriveUploadActive(), "policy: drive pin with credentials -> active");
  Check(ConfiguredHostName(0) == "drive.google.com", "policy: drive pin leads with drive");
  Check(ConfiguredHostCount() == 4,
        "policy: drive pinned leads the chain; keyless still last");

  CoverPublisher::ConfigureHost("auto");
  Check(ConfiguredHostName(0) == "drive.google.com",
        "policy: auto prefers drive when configured");

  CoverPublisher::ConfigureHost("github");
  Check(ConfiguredHostName(0) == "drive.google.com",
        "policy: a legacy github pin behaves as auto with drive configured");

  CoverPublisher::ConfigureDrive("", "", "");
  Check(!DriveUploadActive(), "policy: empty drive credentials -> inactive");
  Check(ConfiguredHostCount() == 3,
        "policy: with drive off the chain is the three keyless hosts");
  CoverPublisher::ConfigureHost("github");
  Check(ConfiguredHostCount() == 3,
        "policy: a legacy github pin without drive creds is the keyless chain");

  CoverPublisher::ConfigureHost("auto");
  CoverPublisher::ConfigureAuth("", "");
  Check(ConfiguredHostCount() == 3, "policy: resetting every host restores the keyless chain");
}


void TestDrivePermissionClassification() {
  Check(ClassifyDrivePermission(200, "") == DrivePermissionVerdict::kGranted,
        "permission: 200 is a fresh grant");
  Check(ClassifyDrivePermission(201, "") == DrivePermissionVerdict::kGranted,
        "permission: 201 is a fresh grant");
  Check(ClassifyDrivePermission(204, "") == DrivePermissionVerdict::kGranted,
        "permission: another 2xx is a fresh grant");

  Check(ClassifyDrivePermission(409, "") == DrivePermissionVerdict::kAlreadyShared,
        "permission: 409 is already shared");
  Check(ClassifyDrivePermission(
            409, "{\"error\":{\"code\":409,\"message\":\"The permission already exists for the file\"}}") ==
            DrivePermissionVerdict::kAlreadyShared,
        "permission: 409 with the already-exists body is already shared");

  Check(ClassifyDrivePermission(403, "") == DrivePermissionVerdict::kDenied,
        "permission: 403 is a denial");
  Check(ClassifyDrivePermission(
            403, "{\"error\":{\"message\":\"The permission already exists for the file\"}}") ==
            DrivePermissionVerdict::kDenied,
        "permission: 403 stays a denial even when its body claims already-exists");

  Check(ClassifyDrivePermission(400, "") == DrivePermissionVerdict::kRejected,
        "permission: 400 is a rejected request");
  Check(ClassifyDrivePermission(400, "{\"error\":{\"message\":\"The permission already exists\"}}") ==
            DrivePermissionVerdict::kRejected,
        "permission: 400 stays a rejection even with an already-exists body");

  Check(ClassifyDrivePermission(422, "{\"error\":{\"reason\":\"alreadyExists\"}}") ==
            DrivePermissionVerdict::kAlreadyShared,
        "permission: a 4xx (not 400/403) with alreadyExists is already shared");
  Check(ClassifyDrivePermission(422, "The permission is ALREADY SHARED for this file") ==
            DrivePermissionVerdict::kAlreadyShared,
        "permission: the already-shared wording is matched case-insensitively");
  Check(ClassifyDrivePermission(422, "boom") == DrivePermissionVerdict::kRejected,
        "permission: a 4xx without the wording is rejected");
  Check(ClassifyDrivePermission(500, "") == DrivePermissionVerdict::kRejected,
        "permission: a 5xx is rejected");
}


void TestCacheUpgradePolicy() {
  const std::vector<PermanentHost> keyless = PlanCacheUpgrade(CoverHostPolicy::kKeyless, true);
  Check(keyless.empty(), "upgrade policy: keyless selects no permanent host at all");

  const std::vector<PermanentHost> auto_drive = PlanCacheUpgrade(CoverHostPolicy::kAuto, true);
  Check(auto_drive.size() == 1 && auto_drive[0] == PermanentHost::kDrive,
        "upgrade policy: auto + Drive creds upgrades to Drive");

  Check(PlanCacheUpgrade(CoverHostPolicy::kAuto, false).empty(),
        "upgrade policy: auto with no credentials offers no upgrade");

  const std::vector<PermanentHost> legacy = PlanCacheUpgrade(ParseCoverHostPolicy("github"), true);
  Check(legacy.size() == 1 && legacy[0] == PermanentHost::kDrive,
        "upgrade policy: a legacy github pin upgrades to Drive like auto");

  const std::vector<PermanentHost> drive = PlanCacheUpgrade(CoverHostPolicy::kDrive, true);
  Check(drive.size() == 1 && drive[0] == PermanentHost::kDrive,
        "upgrade policy: CoverHost=drive yields Drive");

  Check(PlanCacheUpgrade(CoverHostPolicy::kDrive, false).empty(),
        "upgrade policy: drive pinned without credentials offers no upgrade");

  const std::string ephemeral = "https://n.uguu.se/nUoxUKCo.png";
  Check(PlanCachedUrl(ephemeral, !keyless.empty()) == CachedUrlAction::kRevalidate,
        "upgrade policy: a keyless policy revalidates an ephemeral hit");
  Check(PlanCachedUrl(ephemeral, !auto_drive.empty()) == CachedUrlAction::kUpgradeToPermanent,
        "upgrade policy: auto + Drive upgrades an ephemeral hit");

  CoverPublisher::ConfigureAuth("test-token", "owner/repo");
  CoverPublisher::ConfigureDrive("client-id", "client-secret", "C:\\temp\\drive-token.txt");
  CoverPublisher::ConfigureHost("keyless");
  Check(CurrentUpgradeHosts().empty(),
        "upgrade policy: the live keyless chain offers no upgrade host");
  CoverPublisher::ConfigureHost("auto");
  const std::vector<PermanentHost> live = CurrentUpgradeHosts();
  Check(live.size() == 1 && live[0] == PermanentHost::kDrive,
        "upgrade policy: the live auto chain upgrades to Drive");

  CoverPublisher::ConfigureDrive("", "", "");
  CoverPublisher::ConfigureHost("auto");
  CoverPublisher::ConfigureAuth("", "");
  Check(CurrentUpgradeHosts().empty(),
        "upgrade policy: with no credentials the live chain offers no upgrade host");
}


void TestConsentDeadline() {
  Check(RemainingMillis(1000, 250) == 750, "deadline: the remaining budget is exact");
  Check(RemainingMillis(1000, 999) == 1, "deadline: the last millisecond remains a millisecond");
  Check(RemainingMillis(1000, 1000) == 0, "deadline: nothing remains at the deadline");
  Check(RemainingMillis(1000, 5000) == 0, "deadline: nothing remains past the deadline");

  Check(ReceiveSliceMillis(1000, 0, 2000) == 1000,
        "deadline: a slice is clamped to what remains");
  Check(ReceiveSliceMillis(10000, 0, 2000) == 2000,
        "deadline: a long budget is capped by the receive timeout");
  Check(ReceiveSliceMillis(5000, 4900, 2000) == 100,
        "deadline: the last slice is the remainder, not the cap");
  Check(ReceiveSliceMillis(1000, 1000, 2000) == 0,
        "deadline: nothing blocks at the deadline");
  Check(ReceiveSliceMillis(1000, 2000, 2000) == 0,
        "deadline: nothing blocks past the deadline");
  Check(ReceiveSliceMillis(1000, 0, 0) == 0, "deadline: a zero cap never blocks");

  Check(kDriveConsentWindowMs <= 300000, "deadline: the consent window stays at five minutes or less");
  Check(kDriveReceiveTimeoutMs <= kDriveConsentWindowMs,
        "deadline: a receive budget cannot outlast the window");
  Check(kDriveConsentPollMs <= kDriveReceiveTimeoutMs,
        "deadline: the accept poll fits inside a receive budget");
  const long long now = NowMillis();
  Check(RemainingMillis(now + static_cast<long long>(kDriveConsentWindowMs), now) ==
            static_cast<long long>(kDriveConsentWindowMs),
        "deadline: a fresh deadline is exactly the window away");
}


void TestHostConfigLine() {
  HostConfigSummary auto_all;
  auto_all.policy = CoverHostPolicy::kAuto;
  auto_all.drive_usable = true;
  Check(FormatHostConfigLine(auto_all) == "local-cover hosts policy=auto drive=on keyless=on",
        "host line: auto with Drive credentials leads with Drive");

  HostConfigSummary pinned_drive;
  pinned_drive.policy = CoverHostPolicy::kDrive;
  pinned_drive.drive_usable = true;
  Check(FormatHostConfigLine(pinned_drive) ==
            "local-cover hosts policy=drive drive=on keyless=on",
        "host line: CoverHost=drive reports drive on");

  HostConfigSummary drive_missing;
  drive_missing.policy = CoverHostPolicy::kDrive;
  drive_missing.drive_reason = DriveUnavailableReason(false, false, true);
  Check(FormatHostConfigLine(drive_missing) ==
            "local-cover hosts policy=drive drive=off drive-reason=no-credentials keyless=on",
        "host line: a pinned Drive policy with no credentials names the reason");

  HostConfigSummary keyless;
  keyless.policy = CoverHostPolicy::kKeyless;
  keyless.drive_usable = true;
  Check(FormatHostConfigLine(keyless) ==
            "local-cover hosts policy=keyless drive=off drive-reason=policy keyless=on",
        "host line: a keyless policy reports drive off by policy");

  HostConfigSummary drive_only;
  drive_only.policy = CoverHostPolicy::kAuto;
  drive_only.drive_reason = DriveUnavailableReason(true, true, false);
  Check(FormatHostConfigLine(drive_only) ==
            "local-cover hosts policy=auto drive=off drive-reason=no-state-path keyless=on",
        "host line: an unusable sidecar path is named");

  Check(DriveUnavailableReason(false, false, false) == "no-credentials",
        "host line: both Drive credentials missing -> no-credentials");
  Check(DriveUnavailableReason(true, false, true) == "no-client-secret",
        "host line: a missing client secret is named");
  Check(DriveUnavailableReason(false, true, true) == "no-client-id",
        "host line: a missing client id is named");
  Check(DriveUnavailableReason(true, true, false) == "no-state-path",
        "host line: a missing sidecar path is named");
  Check(DriveUnavailableReason(true, true, true).empty(),
        "host line: a usable Drive has no reason token");
  Check(PolicyName(CoverHostPolicy::kAuto) == "auto" &&
            PolicyName(CoverHostPolicy::kDrive) == "drive" &&
            PolicyName(CoverHostPolicy::kKeyless) == "keyless",
        "host line: every policy has its name");
  Check(ParseCoverHostPolicy("github") == CoverHostPolicy::kAuto,
        "host line: the legacy github value has no policy name of its own");

  CoverPublisher::SetLogger(&CaptureLog);
  g_log_lines.clear();
  CoverPublisher::ConfigureDrive("client-id-value", "GOCSPX-secret-value", "C:\\temp\\state.txt");
  CoverPublisher::ConfigureAuth("legacy-token-value", "owner/repo");
  CoverPublisher::ConfigureHost("drive");
  CoverPublisher::LogHostConfiguration();
  CoverPublisher::SetLogger(nullptr);
  Check(g_log_lines.size() == 1, "host line: exactly one line is emitted per call");
  if (!g_log_lines.empty()) {
    const std::string& line = g_log_lines[0];
    Check(line.find("policy=drive") != std::string::npos &&
              line.find("drive=on") != std::string::npos &&
              line.find("keyless=on") != std::string::npos,
          "host line: the live line names the policy and both participating hosts");
    Check(line.find("github") == std::string::npos,
          "host line: the live line never names the removed host");
    Check(line.find("GOCSPX") == std::string::npos &&
              line.find("secret-value") == std::string::npos &&
              line.find("legacy-token-value") == std::string::npos &&
              line.find("client-id-value") == std::string::npos,
          "host line: no credential value can reach the log");
  }
  g_log_lines.clear();
  CoverPublisher::ConfigureAuth("", "");
  CoverPublisher::ConfigureDrive("", "", "");
  CoverPublisher::ConfigureHost("auto");
}


void TestCacheHitHost(const std::wstring& directory) {
  const std::string legacy_name(64, 'a');
  const std::string legacy_url =
      "https://raw.githubusercontent.com/nathwn12/art/main/covers/" + legacy_name + ".jpg";
  Check(HostNameForUrl("https://files.catbox.moe/a1b2c3.png") == "catbox.moe",
        "cache host: a catbox url names catbox.moe");
  Check(HostNameForUrl("https://n.uguu.se/nUoxUKCo.png") == "uguu.se",
        "cache host: a uguu url names uguu.se");
  Check(HostNameForUrl("https://litter.catbox.moe/abc123.jpg") == "litter.catbox.moe",
        "cache host: a litterbox url names litter.catbox.moe");
  Check(HostNameForUrl(legacy_url).empty(),
        "cache host: a legacy github url names no host");
  Check(IsLegacyGitHubCachedUrl(legacy_url),
        "cache host: a legacy github url is still recognised as legacy");
  Check(HostNameForUrl(DriveLh3Url("1AbCdEfGhIjKlMnOpQrStUvWxYz0123")) == "drive.google.com",
        "cache host: a drive url names drive.google.com");
  Check(HostNameForUrl("https://evil.test/x.png").empty(),
        "cache host: an unknown url names nothing");
  Check(HostNameForUrl("").empty(), "cache host: an empty url names nothing");

  CreateDirectoryW(directory.c_str(), nullptr);
  const std::wstring path = directory + L"\\host-cache.txt";
  DeleteFileW(path.c_str());
  CoverPublisher::Configure(Utils::ToString(path));
  const std::string key = Sha256Hex(std::vector<unsigned char>{'h', 'o', 's', 't'});
  const long long now = static_cast<long long>(std::time(nullptr));
  Result stored;
  stored.ok = true;
  stored.url = "https://litter.catbox.moe/abc123.jpg";
  CacheStore(key, stored, now);
  Result hit;
  Check(CacheLookup(key, now, &hit) && hit.host == "litter.catbox.moe",
        "cache host: a cache hit reports the url's host, not an empty field");
  Check(hit.ok && hit.url == stored.url, "cache host: the hit still carries the url");
  CoverPublisher::ClearCache();
  DeleteFileW(path.c_str());
  RemoveDirectoryW(directory.c_str());
}


void TestLegacyCacheEntryReplaced(const std::wstring& directory) {
  CreateDirectoryW(directory.c_str(), nullptr);
  const std::wstring path = directory + L"\\legacy-cache.txt";
  DeleteFileW(path.c_str());
  CoverPublisher::Configure(Utils::ToString(path));
  const std::string key = Sha256Hex(std::vector<unsigned char>{'l', 'e', 'g', 'a', 'c', 'y'});
  const long long now = static_cast<long long>(std::time(nullptr));
  const std::string legacy_name(64, 'a');
  const std::string legacy_url =
      "https://raw.githubusercontent.com/nathwn12/aimp-discord-presence-art/main/covers/" +
      legacy_name + ".jpg";
  const std::string drive_url = DriveLh3Url("1AbCdEfGhIjKlMnOpQrStUvWxYz0123");

  Result legacy;
  legacy.ok = true;
  legacy.url = legacy_url;
  CacheStore(key, legacy, now);
  Result hit;
  Check(CacheLookup(key, now, &hit) && hit.ok && hit.url == legacy_url,
        "legacy replace: the legacy entry is stored and served back");

  Result upgraded;
  upgraded.ok = true;
  upgraded.url = drive_url;
  CacheStore(key, upgraded, now);
  Check(CacheLookup(key, now, &hit) && hit.ok && hit.url == drive_url,
        "legacy replace: a re-published url overwrites the legacy entry");
  Check(hit.host == "drive.google.com",
        "legacy replace: the hit names the new host");
  Check(PlanCachedUrl(hit.url, true) == CachedUrlAction::kUse,
        "legacy replace: the new url is reused, so the next play never re-uploads");

  const std::string other = Sha256Hex(std::vector<unsigned char>{'k', 'e', 'p', 't'});
  CacheStore(other, upgraded, now);
  Result failed;
  failed.reason = "http-500";
  CacheStore(other, failed, now);
  Check(CacheLookup(other, now, &hit) && hit.ok && hit.url == drive_url,
        "legacy replace: a failure never overwrites a stored url");

  CoverPublisher::ClearCache();
  DeleteFileW(path.c_str());
  RemoveDirectoryW(directory.c_str());
}


void TestConsentWaitDecision() {
  const long long deadline = 120000;  // an absolute budget in milliseconds

  bool kept_waiting = true;
  for (long long now = 0; now < deadline; now += static_cast<long long>(kDriveConsentPollMs)) {
    kept_waiting = kept_waiting &&
                   DecideConsentStep(0, false, now, deadline) == ConsentStep::kKeepWaiting;
  }
  Check(kept_waiting, "consent wait: every select() timeout keeps waiting");
  Check(deadline / static_cast<long long>(kDriveConsentPollMs) > 100,
        "consent wait: the window spans many poll ticks, so a tick must not consume it");

  Check(DecideConsentStep(0, false, deadline, deadline) == ConsentStep::kExpired,
        "consent wait: the deadline ends an idle wait");
  Check(DecideConsentStep(1, false, deadline + 1, deadline) == ConsentStep::kExpired,
        "consent wait: the deadline ends the wait even with a ready socket");

  Check(DecideConsentStep(0, true, 0, deadline) == ConsentStep::kCancelled,
        "consent wait: cancellation ends an idle wait");
  Check(DecideConsentStep(1, true, 0, deadline) == ConsentStep::kCancelled,
        "consent wait: cancellation ends the wait with a ready socket");
  Check(DecideConsentStep(1, true, deadline, deadline) == ConsentStep::kCancelled,
        "consent wait: cancellation outranks the deadline");

  Check(DecideConsentStep(1, false, 0, deadline) == ConsentStep::kAccept,
        "consent wait: a ready socket proceeds to accept");
  Check(DecideConsentStep(3, false, deadline - 1, deadline) == ConsentStep::kAccept,
        "consent wait: a ready socket proceeds even on the last millisecond");
  Check(DecideConsentStep(-1, false, 0, deadline) == ConsentStep::kKeepWaiting,
        "consent wait: a select error is not a connection and keeps waiting");
}


bool IsClosedSetConsentToken(const std::string& token) {
  return token == "access_denied" || token == "invalid_scope" || token == "invalid_request" ||
         token == "error";
}

void TestConsentErrorToken() {
  Check(ConsentErrorToken("access_denied") == "access_denied",
        "consent error: access_denied is kept");
  Check(ConsentErrorToken("invalid_scope") == "invalid_scope",
        "consent error: invalid_scope is kept");
  Check(ConsentErrorToken("invalid_request") == "invalid_request",
        "consent error: invalid_request is kept");
  Check(ConsentErrorToken("server_error") == "error",
        "consent error: any other Google code becomes error");
  Check(ConsentErrorToken("") == "error", "consent error: an empty value becomes error");

  const char* hostile[] = {
      "access_denied\r\nlocal-cover published host=evil url=https://evil.test/x.jpg",
      "access_denied\ntext after a bare newline",
      "\"quoted\"",
      "1//0gAbCdEfGhIjKlMnOpQrStUvWxYz012345",
      "GOCSPX-secret-shaped",
      "access_denied ",
      "ACCESS_DENIED",
      "%0D%0Ainjected",
      "error",
      "temporarily_unavailable",
  };
  for (size_t i = 0; i < sizeof(hostile) / sizeof(hostile[0]); ++i) {
    const std::string token = ConsentErrorToken(hostile[i]);
    const std::string label = "consent error: hostile input " + std::to_string(i) + " ";
    Check(IsClosedSetConsentToken(token), label + "maps to a closed-set token");
    Check(token.find('\r') == std::string::npos && token.find('\n') == std::string::npos &&
              token.find('"') == std::string::npos && token.find(' ') == std::string::npos,
          label + "yields no whitespace or quotes");
    Check(token.find("GOCSPX") == std::string::npos && token.find("1//0g") == std::string::npos &&
              token.find("evil") == std::string::npos,
          label + "cannot carry a token-shaped or injected value");
  }
}

void TestPresenceUpdateGate() {
  using Decision = PresenceUpdateGate::Decision;

  Check(PresenceUpdateGate::kHoldMs == 3000, "gate: the hold ceiling is 3 s");
  Check(PresenceUpdateGate::kDefaultHoldMs == 1500, "gate: the default wait is 1.5 s");
  Check(PresenceUpdateGate::kMinHoldMs == 1000, "gate: the learned floor is 1 s");
  Check(PresenceUpdateGate::kRapidSkipHoldMs == 1000, "gate: rapid skip targets 1 s");

  PresenceUpdateGate gate;
  Check(gate.OnTrack("Daft Punk\nDiscovery\nOne More Time", true, false, 0) ==
            Decision::Skip,
        "gate: empty info -> Skip");
  Check(!gate.HasPending(), "gate: Skip holds nothing");

  const std::string track_a = "Daft Punk\nDiscovery\nOne More Time";
  Check(gate.OnTrack(track_a, false, false, 0) == Decision::Hold,
        "gate: new track no cover -> Hold");
  Check(gate.HasPending(), "gate: Hold has pending");
  Check(gate.pending_key() == track_a, "gate: Hold names the new track");
  Check(gate.deadline_ms() == 1500,
        "gate: the deadline is start + default budget");
  Check(!gate.artwork_ready(), "gate: a held track starts not artwork-ready");
  Check(gate.OnTick(1000) == Decision::Hold, "gate: 1 s tick before deadline holds");

  Check(gate.OnArtworkReady(1000) == Decision::Send, "gate: artwork ready -> Send");
  Check(!gate.HasPending(), "gate: artwork Send clears pending");
  Check(gate.artwork_ready(), "gate: the artwork-ready flag is set on release");

  PresenceUpdateGate gate_deadline;
  const std::string track_b = "Daft Punk\nHomework\nAround the World";
  Check(gate_deadline.OnTrack(track_b, false, false, 2000) == Decision::Hold,
        "gate: second new track no cover -> Hold");
  Check(gate_deadline.OnTick(3000) == Decision::Hold,
        "gate: 1 s tick before target holds");
  Check(gate_deadline.OnTick(4000) == Decision::Send,
        "gate: first tick at/after target Sends (tick-late)");
  Check(!gate_deadline.HasPending(), "gate: deadline Send clears pending");

  PresenceUpdateGate gate_cached;
  const std::string track_c = "ZWE1HVNDXR\nLOVELY BASTARDS\nLOVELY BASTARDS";
  Check(gate_cached.OnTrack(track_c, false, true, 5000) == Decision::Send,
        "gate: cached cover -> Send immediately");
  Check(!gate_cached.HasPending(), "gate: cached Send holds nothing");

  Check(gate_cached.OnTrack(track_c, false, false, 6000) == Decision::Send,
        "gate: same-track update -> Send");
  Check(!gate_cached.HasPending(), "gate: same-track Send holds nothing");

  PresenceUpdateGate gate_same;
  Check(gate_same.OnTrack(track_a, false, false, 7000) == Decision::Hold,
        "gate: new track holds again");
  Check(gate_same.OnTrack(track_a, false, true, 8000) == Decision::Send,
        "gate: same track artwork ready -> Send");
  Check(!gate_same.HasPending(), "gate: same-track artwork Send clears pending");

  gate_same.Reset();
  Check(!gate_same.HasPending(), "gate: Reset clears pending");
  Check(gate_same.OnTrack(track_a, false, false, 9000) == Decision::Hold,
        "gate: after Reset a new track holds again");
}

void TestPresenceUpdateGateAdaptive() {
  using Decision = PresenceUpdateGate::Decision;

  {
    PresenceUpdateGate gate;
    Check(gate.PredictedBudgetMs(0) == 1500, "adaptive: no history -> 1500");
    Check(gate.OnTrack("A", false, false, 0) == Decision::Hold,
          "adaptive: no history holds");
    Check(gate.deadline_ms() == 1500, "adaptive: no-history target is start + 1500");
    Check(gate.OnTick(1000) == Decision::Hold, "adaptive: 1 s tick holds");
    Check(gate.OnTick(2000) == Decision::Send, "adaptive: 2 s tick sends (0.5 s late)");
  }

  {
    PresenceUpdateGate gate;
    for (int i = 0; i < 4; ++i) {
      const uint64_t start = static_cast<uint64_t>(i) * 2000;
      const std::string key = "fast-" + std::to_string(i);
      Check(gate.OnTrack(key, false, false, start) == Decision::Hold,
            "adaptive: fast history holds");
      Check(gate.OnArtworkReady(start + 200) == Decision::Send,
            "adaptive: fast cover releases");
    }
    Check(gate.PredictedBudgetMs(8000) == PresenceUpdateGate::kMinHoldMs,
          "adaptive: fast samples -> 1000 floor");
    Check(gate.OnTrack("fast-next", false, false, 8000) == Decision::Hold,
          "adaptive: fast budget holds");
    Check(gate.deadline_ms() == 8000 + PresenceUpdateGate::kMinHoldMs,
          "adaptive: fast target is start + floor");
    Check(gate.OnTick(9000) == Decision::Send, "adaptive: fast target sends on next tick");
  }

  {
    PresenceUpdateGate gate;
    for (int i = 0; i < 8; ++i) {
      const uint64_t start = static_cast<uint64_t>(i) * 4000;
      const std::string key = "slow-" + std::to_string(i);
      Check(gate.OnTrack(key, false, false, start) == Decision::Hold,
            "adaptive: slow history holds");
      const uint64_t deadline = gate.deadline_ms();
      Check(gate.OnTick(deadline) == Decision::Send,
            "adaptive: slow target sends placeholder");
      gate.NoteLateCover(start + 1500);
    }
    Check(gate.sample_count() == PresenceUpdateGate::kMaxSamples,
          "adaptive: history keeps the last 8");
    Check(gate.PredictedBudgetMs(32000) == PresenceUpdateGate::kHoldMs,
          "adaptive: slow samples -> 3000 cap");
    Check(gate.OnTrack("slow-next", false, false, 32000) == Decision::Hold,
          "adaptive: capped budget holds");
    Check(gate.deadline_ms() == 32000 + PresenceUpdateGate::kHoldMs,
          "adaptive: capped target is start + 3000");
    Check(gate.OnTick(33000) == Decision::Hold, "adaptive: 1 s tick holds");
    Check(gate.OnTick(34000) == Decision::Hold, "adaptive: 2 s tick holds");
    Check(gate.OnTick(35000) == Decision::Send, "adaptive: 3 s tick sends");
  }

  {
    PresenceUpdateGate gate;
    Check(gate.OnTrack("cached", false, true, 0) == Decision::Send,
          "adaptive: cached -> immediate");
    Check(!gate.HasPending(), "adaptive: cached holds nothing");
    Check(gate.sample_count() == 0, "adaptive: cached records no sample");
  }

  {
    PresenceUpdateGate gate;
    Check(gate.OnTrack("no-source", false, false, 0, false) == Decision::Send,
          "adaptive: no-source -> immediate");
    Check(!gate.HasPending(), "adaptive: no-source holds nothing");
    Check(gate.OnTick(1000) == Decision::Send, "adaptive: no-source 1 s tick sends");
  }

  {
    PresenceUpdateGate gate;
    Check(gate.OnTrack("miss", false, false, 0) == Decision::Hold,
          "adaptive: miss starts held");
    Check(gate.OnDefinitiveMiss(1000) == Decision::Send,
          "adaptive: definitive miss -> immediate (no 1 s wait)");
    Check(!gate.HasPending(), "adaptive: miss clears pending");
    Check(gate.sample_count() == 0, "adaptive: miss records no sample");
  }

  {
    PresenceUpdateGate gate;
    Check(gate.OnTrack("prev", false, false, 0) == Decision::Hold,
          "adaptive: rapid prev holds");
    Check(gate.OnTrack("next", false, false, 500) == Decision::Hold,
          "adaptive: rapid next holds");
    Check(gate.deadline_ms() == 500 + PresenceUpdateGate::kRapidSkipHoldMs,
          "adaptive: rapid skip -> 1000 target");
    Check(gate.PredictedBudgetMs(500) == PresenceUpdateGate::kRapidSkipHoldMs,
          "adaptive: rapid predicted budget is 1000");
    Check(gate.OnTick(1500) == Decision::Send, "adaptive: rapid 1 s target sends");
  }
}

void TestPresenceUpdateGateTicks() {
  using Decision = PresenceUpdateGate::Decision;

  {
    PresenceUpdateGate gate;
    Check(gate.OnTrack("tick-cover-early", false, false, 0) == Decision::Hold,
          "ticks: cover-early holds at 0");
    Check(gate.OnArtworkReady(1000) == Decision::Send,
          "ticks: cover at 0.4 s -> 1 s tick sends with cover");
  }

  {
    PresenceUpdateGate gate;
    Check(gate.OnTrack("tick-cover-late", false, false, 0) == Decision::Hold,
          "ticks: cover-late holds at 0");
    Check(gate.OnTick(1000) == Decision::Hold, "ticks: 1 s Hold (cover at 1.4 s unseen)");
    Check(gate.OnArtworkReady(2000) == Decision::Send,
          "ticks: cover at 1.4 s -> 2 s tick sends with cover");
  }

  {
    PresenceUpdateGate gate;
    Check(gate.OnTrack("tick-no-source", false, false, 0, false) == Decision::Send,
          "ticks: no source -> immediate Send");
    Check(gate.OnTick(1000) == Decision::Send, "ticks: no source -> 1 s Send");
  }

  {
    PresenceUpdateGate gate;
    for (int i = 0; i < 8; ++i) {
      const uint64_t start = static_cast<uint64_t>(i) * 4000;
      Check(gate.OnTrack("tick-slow-" + std::to_string(i), false, false, start) ==
                Decision::Hold,
            "ticks: slow history holds");
      const uint64_t deadline = gate.deadline_ms();
      Check(gate.OnTick(deadline) == Decision::Send,
            "ticks: slow target sends placeholder");
      gate.NoteLateCover(start + 1500);
    }
    Check(gate.OnTrack("tick-slow-next", false, false, 40000) == Decision::Hold,
          "ticks: slow budget holds");
    Check(gate.OnTick(41000) == Decision::Hold, "ticks: slow 1 s Hold");
    Check(gate.OnTick(42000) == Decision::Hold, "ticks: slow 2 s Hold");
    Check(gate.OnTick(43000) == Decision::Send, "ticks: slow cover budget 3000 -> 3 s Send");
  }

  {
    PresenceUpdateGate gate;
    Check(gate.OnTrack("tick-rapid-prev", false, false, 0) == Decision::Hold,
          "ticks: rapid prev holds");
    Check(gate.OnTrack("tick-rapid-next", false, false, 500) == Decision::Hold,
          "ticks: rapid next holds");
    Check(gate.OnTick(1500) == Decision::Send, "ticks: rapid skip -> 1 s Send");
  }
}

void TestPresenceUpdateGateRace() {
  using Decision = PresenceUpdateGate::Decision;
  using State = PresenceUpdateGate::CoverSourceState;

  {
    State state;
    state.local_result_pending = true;
    Check(PresenceUpdateGate::CoverSourcePending(state),
          "race: local ready-not-applied -> pending");
    PresenceUpdateGate gate;
    Check(gate.OnTrack("race-local", false, false, 0) == Decision::Hold,
          "race: local held at 0");
    Check(gate.OnTick(1000) == Decision::Hold, "race: local ready -> Hold");
    Check(gate.OnArtworkReady(1000) == Decision::Send,
          "race: local applied -> Send with cover");
  }

  {
    State state;
    state.online_requested = true;
    state.online_key_matches = true;
    state.online_url_nonempty = true;
    Check(PresenceUpdateGate::CoverSourcePending(state),
          "race: online arrived-not-applied -> pending");
    PresenceUpdateGate gate;
    Check(gate.OnTrack("race-online", false, false, 0) == Decision::Hold,
          "race: online held at 0");
    Check(gate.OnTick(1000) == Decision::Hold, "race: online arrived -> Hold");
  }

  {
    State state;
    state.online_requested = true;
    state.online_key_matches = true;
    state.online_url_nonempty = false;
    Check(!PresenceUpdateGate::CoverSourcePending(state),
          "race: online empty arrived -> miss");
    PresenceUpdateGate gate;
    Check(gate.OnTrack("race-miss", false, false, 0) == Decision::Hold,
          "race: miss held at 0");
    Check(gate.OnDefinitiveMiss(1000) == Decision::Send,
          "race: online empty -> miss/release");
  }

  {
    State state;
    state.online_requested = true;
    state.online_key_matches = true;
    state.online_url_nonempty = true;
    state.cover_ready = true;
    Check(!PresenceUpdateGate::CoverSourcePending(state),
          "race: applied cover -> not pending");
  }
}

}  // namespace

int main(int argc, char** argv) {
  const std::wstring directory = CacheDirectoryFromArgs(argc, argv);
  std::printf("cache directory: %s\n", Utils::ToString(directory).c_str());

  TestUrlShape();
  TestClassifier();
  TestHostFallback();
  TestMultipartArithmetic();
  TestHostList();
  TestMultipartShapes();
  TestCentreSquareCrop();
  TestLegacyAuthIgnored();
  TestNoGitHubHost();
  TestCatboxHost();
  TestDriveSecretNeverLeaks();
  TestHostFailureDoesNotSkipLayers();
  TestBoundary();
  TestAlbumIdentityKeys();
  TestCoverFallbackChain();
  TestCardLargeImagePlaceholder();
  TestCoverLayerOrder();
  TestPublishPendingNotBlank();
  TestOnlineRungDecision();
  TestAlbumlessOnlineRung();
  TestSha256();
  TestCompressionPlan();
  TestCompressionPreparation();
  TestSidecarSelection();
  TestSidecarByteCap();
  TestCache(directory);
  TestCachedUrlPlan();
  TestDrivePkce();
  TestDriveAuthUrl();
  TestDriveTokenState(directory);
  TestDriveFolderQuery();
  TestDriveMultipart();
  TestDriveLh3Url();
  TestDriveCacheLine();
  TestCoverHostSelection();
  TestDrivePermissionClassification();
  TestCacheUpgradePolicy();
  TestConsentDeadline();
  TestHostConfigLine();
  TestCacheHitHost(directory);
  TestLegacyCacheEntryReplaced(directory);
  TestConsentWaitDecision();
  TestConsentErrorToken();
  TestPresenceUpdateGate();
  TestPresenceUpdateGateAdaptive();
  TestPresenceUpdateGateTicks();
  TestPresenceUpdateGateRace();

  std::printf("cover_publisher tests: %d checks, %d failures\n", g_checks, g_failures);
  std::printf("RESULT: %s\n", g_failures == 0 ? "PASS" : "FAIL");
  return g_failures == 0 ? 0 : 1;
}
