// SPDX-License-Identifier: Apache-2.0
#include <cx/api/static_mount.hpp>
#include <cx/http/media.hpp>

#include <algorithm>
#include <cctype>
#include <system_error>
#include <vector>

namespace cx::api {
namespace {

bool safe_component(std::string_view value) {
    if (value.empty() || value == "." || value == "..") return false;
    for (const unsigned char ch : value) {
        if (ch < 0x20 || ch == 0x7f || ch == '/' || ch == '\\' || ch == ':') return false;
    }
    return true;
}

int hex_value(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::optional<std::filesystem::path> decode_relative(std::string_view encoded, std::size_t limit) {
    if (encoded.size() > limit) return {};
    std::filesystem::path result;
    std::string component;
    for (std::size_t i = 0; i <= encoded.size(); ++i) {
        if (i == encoded.size() || encoded[i] == '/') {
            if (!safe_component(component)) return {};
            result /= std::filesystem::u8path(component);
            component.clear();
            continue;
        }
        unsigned char ch = static_cast<unsigned char>(encoded[i]);
        if (ch == '%') {
            if (i + 2 >= encoded.size()) return {};
            const int hi = hex_value(static_cast<unsigned char>(encoded[i + 1]));
            const int lo = hex_value(static_cast<unsigned char>(encoded[i + 2]));
            if (hi < 0 || lo < 0) return {};
            ch = static_cast<unsigned char>((hi << 4) | lo);
            i += 2;
        }
        component.push_back(static_cast<char>(ch));
    }
    return result;
}

bool contained(const std::filesystem::path& root, const std::filesystem::path& candidate) {
    auto a = root.begin(), b = candidate.begin();
    for (; a != root.end(); ++a, ++b) {
        if (b == candidate.end() || *a != *b) return false;
    }
    return true;
}

std::string content_type(const std::filesystem::path& path) {
    const auto ext = path.extension().string();
    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".js" || ext == ".mjs") return "text/javascript; charset=utf-8";
    if (ext == ".json" || ext == ".map") return "application/json";
    if (ext == ".txt") return "text/plain; charset=utf-8";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".gif") return "image/gif";
    if (ext == ".webp") return "image/webp";
    if (ext == ".ico") return "image/x-icon";
    if (ext == ".wasm") return "application/wasm";
    if (ext == ".pdf") return "application/pdf";
    return "application/octet-stream";
}

cx::http::Response bad_path() {
    cx::http::Problem p;
    p.status = 400;
    p.title = "Bad Request";
    p.detail = "Invalid static file path";
    return http_error_response(HttpError(std::move(p)));
}

cx::http::Response static_failure() {
    cx::http::Problem p;
    p.status = 404;
    p.title = "Not Found";
    p.detail = "The selected file is unavailable";
    return http_error_response(HttpError(std::move(p)));
}

cx::http::Response serve(const std::filesystem::path& root,std::string_view relative,
                         const StaticMountOptions& options,const cx::http::Request& request) {
    if(relative.size()>options.max_path_bytes)return bad_path();
    std::filesystem::path selected;
    if(relative.empty()) {
        if(!options.index_fallback)return static_failure();
        selected=std::filesystem::u8path(options.index_name);
    } else {
        if(relative.ends_with('/'))relative.remove_suffix(1);
        auto decoded=decode_relative(relative,options.max_path_bytes);
        if(!decoded)return bad_path();
        selected=std::move(*decoded);
    }
    std::error_code ec;
    auto candidate=std::filesystem::canonical(root/selected,ec);
    if(ec||!contained(root,candidate))return static_failure();
    if(std::filesystem::is_directory(candidate,ec)) {
        if(ec||!options.index_fallback)return static_failure();
        candidate=std::filesystem::canonical(candidate/std::filesystem::u8path(options.index_name),ec);
        if(ec||!contained(root,candidate))return static_failure();
    }
    if(!std::filesystem::is_regular_file(candidate,ec)||ec)return static_failure();
    auto path=cx::Path::native(candidate);if(!path)return bad_path();
    cx::fs::FileRef file(std::move(*path));
    auto range=options.range;
    range.content_type=content_type(candidate);
    range.advertise_accept_ranges=true;
    auto response=request.headers.first("If-Range")?cx::http::range_file_response(file,range):
        cx::http::range_file_response(file,request.headers,range);
    if(!response)return file_route_detail::failure(response.error());
    if(request.method=="HEAD")response->body.clear();
    return std::move(*response);
}

} // namespace

std::expected<void, StaticMountError> add_static_mount(App& app, StaticMountOptions options) {
    if (options.url_prefix.empty() || options.url_prefix.front() != '/' ||
        options.url_prefix == "/" || options.url_prefix.back() == '/' ||
        options.url_prefix.find_first_of("?#{}") != std::string::npos ||
        options.max_path_bytes == 0 || options.root.empty() ||
        (options.index_fallback && !safe_component(options.index_name)))
        return std::unexpected(StaticMountError{StaticMountErrorCode::invalid_options,
            "Static mount requires a valid URL prefix, explicit root and positive path bound", {}});
    std::error_code ec;
    const auto root = std::filesystem::canonical(options.root, ec);
    if (ec || !std::filesystem::is_directory(root, ec) || ec)
        return std::unexpected(StaticMountError{StaticMountErrorCode::invalid_options,
            "Static mount root must be an existing directory", {}});

    for(std::size_t begin=1;begin<options.url_prefix.size();) {
        auto end=options.url_prefix.find('/',begin);
        if(end==std::string::npos)end=options.url_prefix.size();
        if(!safe_component(std::string_view(options.url_prefix).substr(begin,end-begin)))
            return std::unexpected(StaticMountError{StaticMountErrorCode::invalid_options,"Invalid mount prefix",{}});
        begin=end+1;
    }
    auto added=app.use([root,options=std::move(options)](const cx::http::Request& request,const cx::http::Handler& next) {
        const std::string_view target=request.target;
        const auto path=target.substr(0,target.find('?'));
        const auto& prefix=options.url_prefix;
        if(!path.starts_with(prefix)||(path.size()>prefix.size()&&path[prefix.size()]!='/'))return next(request);
        if(request.method!="GET"&&request.method!="HEAD") {
            cx::http::Response result;result.status=405;result.reason="Method Not Allowed";
            (void)result.headers.set("Allow","GET, HEAD");return result;
        }
        const auto relative=path.size()==prefix.size()?std::string_view{}:path.substr(prefix.size()+1);
        return serve(root,relative,options,request);
    });
    if(!added)return std::unexpected(StaticMountError{StaticMountErrorCode::route,"Could not register static mount",{}});
    return {};
}
} // namespace cx::api
