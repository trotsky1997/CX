// SPDX-License-Identifier: Apache-2.0
#include <cx/api/docs_page.hpp>

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace cx::api {
namespace {

std::string html_text(std::string_view text) {
    std::string out;
    for (char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&#39;"; break;
        default: out += c; break;
        }
    }
    return out;
}

bool local_document_path(std::string_view path) {
    if(path.empty() || path.front()!='/' || path.starts_with("//")) return false;
    return std::all_of(path.begin(),path.end(),[](unsigned char c) {
        return c>0x20 && c!=0x7f && c!='\\' && c!='?' && c!='#';
    });
}

std::string_view location_name(ParameterLocation location) {
    switch (location) {
    case ParameterLocation::path: return "path";
    case ParameterLocation::query: return "query";
    case ParameterLocation::header: return "header";
    case ParameterLocation::cookie: return "cookie";
    }
    return "unknown";
}

std::string method_name(std::string method) {
    for (char& c : method)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return method;
}

std::string_view method_class(std::string_view method) {
    if (method == "GET") return "get";
    if (method == "POST") return "post";
    if (method == "PUT" || method == "PATCH") return "write";
    if (method == "DELETE") return "del";
    return "other";
}

void schema_block(std::string& out, const cx::json::value& schema) {
    out += "<pre class=\"schema\"><code>";
    out += html_text(cx::json::stringify(schema));
    out += "</code></pre>";
}

void body_block(std::string& out, const BodySpec& body) {
    out += "<div class=\"body-meta\"><code>";
    out += html_text(body.media_type);
    out += "</code>";
    if (body.required) out += " <span class=\"required\">required</span>";
    out += "</div>";
    schema_block(out, body.schema);
}

void request_form(std::string& out,const RouteSpec& route,std::string_view method) {
    const auto methods = {"GET","HEAD","POST","PUT","PATCH","DELETE","OPTIONS"};
    if (std::none_of(methods.begin(),methods.end(),[&](const auto* item){return method==item;})) return;
    if (route.path.empty() || route.path.front()!='/' || route.path.starts_with("//")) return;
    if (route.request_body && (route.request_body->media_type!="application/json" || method=="GET" || method=="HEAD")) return;
    out += "<section><h3>Try request</h3><form class=\"request-form\" data-method=\"";
    out += html_text(method);
    out += "\" data-path=\""+html_text(route.path)+"\">";
    for (const auto& parameter:route.parameters) {
        if (parameter.location==ParameterLocation::cookie) continue;
        out += "<label>"+html_text(parameter.name)+" ("+std::string(location_name(parameter.location))+")";
        out += "<input type=\"text\" data-name=\""+html_text(parameter.name)+"\" data-location=\"";
        out += location_name(parameter.location);
        out += "\"";
        if (parameter.required || parameter.location==ParameterLocation::path) out += " required";
        out += "></label>";
    }
    if (route.request_body) {
        out += "<label>JSON request body<textarea rows=\"5\" data-body";
        if (route.request_body->required) out += " required";
        out += "></textarea></label>";
    }
    out += "<button type=\"submit\">Send request</button><pre class=\"request-result\" aria-live=\"polite\" hidden></pre></form></section>";
}

void operation(std::string& out, const RouteSpec& route, bool interactive_requests) {
    const auto method = method_name(route.method);
    out += "<details class=\"operation\"><summary><span class=\"method ";
    out += method_class(method);
    out += "\">";
    out += html_text(method);
    out += "</span><code class=\"path\">";
    out += html_text(route.path);
    out += "</code><span class=\"summary-text\">";
    out += html_text(route.summary);
    out += "</span><span class=\"expand\" aria-hidden=\"true\"></span></summary>";
    out += "<div class=\"operation-body\">";
    if (!route.operation_id.empty()) {
        out += "<p class=\"identifier\">Operation <code>";
        out += html_text(route.operation_id);
        out += "</code></p>";
    }
    if (!route.description.empty()) {
        out += "<p class=\"description\">";
        out += html_text(route.description);
        out += "</p>";
    }
    if (!route.tags.empty()) {
        out += "<div class=\"tags\">";
        for (const auto& tag : route.tags) {
            out += "<span>";
            out += html_text(tag);
            out += "</span>";
        }
        out += "</div>";
    }
    if (!route.parameters.empty()) {
        out += "<section><h3>Parameters</h3><div class=\"table-wrap\"><table>"
               "<thead><tr><th>Name</th><th>Location</th><th>Metadata</th></tr></thead><tbody>";
        for (const auto& p : route.parameters) {
            out += "<tr><td><code>";
            out += html_text(p.name);
            out += "</code>";
            if (p.required) out += " <span class=\"required\">required</span>";
            out += "</td><td>";
            out += location_name(p.location);
            out += "</td><td>";
            if (!p.description.empty()) {
                out += "<div class=\"description\">";
                out += html_text(p.description);
                out += "</div>";
            }
            schema_block(out, p.schema);
            out += "</td></tr>";
        }
        out += "</tbody></table></div></section>";
    }
    if (route.request_body) {
        out += "<section><h3>Request body</h3>";
        body_block(out, *route.request_body);
        out += "</section>";
    }
    if (!route.responses.empty()) {
        out += "<section><h3>Responses</h3>";
        for (const auto& response : route.responses) {
            out += "<div class=\"response\"><h4><code>";
            out += std::to_string(response.status);
            out += "</code> ";
            out += html_text(response.description);
            out += "</h4>";
            if (response.body) body_block(out, *response.body);
            for(const auto& body:response.additional_bodies) body_block(out,body);
            if(!response.headers.empty()) {
                out += "<h5>Response headers</h5>";
                for(const auto& header:response.headers) {
                    out += "<div class=\"body-meta\"><code>"+html_text(header.name)+"</code>";
                    if(header.required) out += " <span class=\"required\">required</span>";
                    if(!header.description.empty()) out += " "+html_text(header.description);
                    out += "</div>";
                    schema_block(out,header.schema);
                }
            }
            out += "</div>";
        }
        out += "</section>";
    }
    if (interactive_requests) request_form(out,route,method);
    out += "</div></details>\n";
}

constexpr std::string_view page_start = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>)HTML";

constexpr std::string_view page_style = R"HTML(</title>
<style>
:root{color-scheme:light;--ink:#192936;--muted:#526573;--line:#ccd7df;--paper:#f3f6f8;--accent:#155c79;--panel:#fff}
*{box-sizing:border-box}
body{margin:0;background:var(--paper);color:var(--ink);font:15px/1.5 system-ui,sans-serif}
main{max-width:1120px;margin:auto;padding:24px clamp(14px,4vw,48px) 64px}
.masthead{border-top:5px solid var(--accent);border-bottom:1px solid var(--line);padding:16px 0 20px}
.eyebrow,h3,th,.identifier,.method,.toolbar label{font:600 12px/1.4 ui-monospace,Consolas,monospace;letter-spacing:.045em}
.eyebrow{color:var(--accent);text-transform:uppercase}
h1{font-size:clamp(26px,4vw,42px);line-height:1.15;margin:5px 0;overflow-wrap:anywhere}
.version{display:inline-block;border:1px solid var(--line);border-radius:3px;padding:1px 7px;color:var(--muted);font:13px ui-monospace,Consolas,monospace}
.description{white-space:pre-wrap;overflow-wrap:anywhere}
.toolbar{display:flex;align-items:end;gap:12px;flex-wrap:wrap;padding:18px 0}
.toolbar label{display:grid;gap:4px;color:var(--muted)}
.search-label{flex:1;min-width:160px}
input,select{font:inherit;color:var(--ink);border:1px solid var(--line);border-radius:4px;background:var(--panel);padding:9px 10px;min-height:40px}
input:focus-visible,select:focus-visible,summary:focus-visible,a:focus-visible{outline:2px solid var(--accent);outline-offset:2px}
a{color:var(--accent)}
.count{color:var(--muted);font:13px ui-monospace,Consolas,monospace;margin:0 0 10px}
.operation{background:var(--panel);border:1px solid var(--line);border-radius:5px;margin:0 0 7px;overflow:hidden}
summary{display:flex;align-items:center;gap:12px;padding:10px 12px;cursor:pointer;list-style:none;min-height:48px}
summary::-webkit-details-marker{display:none}
summary:hover{background:#eaf1f5}
.method{display:inline-block;min-width:68px;text-align:center;padding:4px 6px;border-radius:3px;background:#e4e9ed;color:#344854;letter-spacing:0}
.get{background:#d9edf5;color:#145571}.post{background:#d7eee2;color:#18583b}.write{background:#f9e7c8;color:#704708}.del{background:#f7dedd;color:#862e29}
code,pre{font-family:ui-monospace,Consolas,monospace}
.path{font-weight:600;overflow-wrap:anywhere;min-width:0}
.summary-text{color:var(--muted);flex:1;overflow-wrap:anywhere}
.expand{margin-left:auto;flex:none;width:9px;height:9px;border-right:2px solid var(--muted);border-bottom:2px solid var(--muted);transform:rotate(45deg);margin-right:4px}
details[open] .expand{transform:rotate(225deg)}
.operation-body{border-top:1px solid var(--line);padding:12px 16px 18px;overflow-wrap:anywhere}
.operation-body p{margin:5px 0 12px}.identifier{color:var(--muted)}
section{margin-top:16px}h3{color:var(--accent);text-transform:uppercase;border-bottom:1px solid var(--line);padding-bottom:5px;margin:0 0 8px}
.table-wrap{overflow-x:auto}table{width:100%;border-collapse:collapse;text-align:left}th,td{padding:7px 9px;vertical-align:top;border-bottom:1px solid var(--line)}th{color:var(--muted)}
.schema{margin:6px 0;background:#edf2f5;border:1px solid #dbe4e9;border-radius:3px;padding:8px 10px;font-size:12px;white-space:pre-wrap;overflow-wrap:anywhere}
.required,.tags span{font-size:12px;border:1px solid var(--line);border-radius:3px;padding:1px 5px;color:var(--muted)}
.required{color:#823b24;border-color:#e4bfae}.tags{display:flex;gap:5px;flex-wrap:wrap}
.response{border-left:2px solid var(--line);padding:2px 10px;margin:8px 0}.response h4{margin:0 0 4px;font-size:14px}.body-meta{font-size:13px}
.request-form{display:grid;gap:8px;max-width:700px}.request-form label{display:grid;gap:3px;font-size:13px;color:var(--muted)}
.request-form textarea{font:13px ui-monospace,Consolas,monospace;padding:8px;border:1px solid var(--line);border-radius:4px;resize:vertical}
.request-form button{justify-self:start;background:var(--accent);color:white;border:0;border-radius:4px;padding:9px 15px;cursor:pointer;font:inherit}
.request-form button:disabled{opacity:.6}.request-result{max-height:320px;overflow:auto;white-space:pre-wrap;background:#edf2f5;padding:10px}
[hidden]{display:none!important}
@media(max-width:600px){summary{flex-wrap:wrap;gap:6px}.summary-text{flex-basis:100%;order:2}.expand{margin-left:auto}.operation-body{padding:10px}}
</style></head><body><main>
)HTML";

constexpr std::string_view page_end = R"HTML(</div>
<p id="empty" hidden>No matching operations.</p>
<script>
(() => {
  const search = document.getElementById('search');
  const method = document.getElementById('method-filter');
  const entries = Array.from(document.querySelectorAll('.operation'));
  const index = entries.map(entry => ({
    entry,
    method: entry.querySelector('.method').textContent,
    text: entry.textContent.toLowerCase()
  }));
  const methods = Array.from(new Set(index.map(item => item.method))).sort();
  for (const name of methods) {
    const option = document.createElement('option');
    option.value = name;
    option.textContent = name;
    method.appendChild(option);
  }
  function filter() {
    const terms = search.value.toLowerCase().trim().split(/\s+/).filter(Boolean);
    let count = 0;
    for (const item of index) {
      const visible = (!method.value || item.method === method.value) &&
        terms.every(term => item.text.includes(term));
      item.entry.hidden = !visible;
      if (visible) ++count;
    }
    document.getElementById('count').textContent = count + ' / ' + index.length + ' operations';
    document.getElementById('empty').hidden = count !== 0;
  }
  search.addEventListener('input', filter);
  method.addEventListener('change', filter);
  filter();
  const responseLimit = 65536;
  async function readResponse(response) {
    if (!response.body) return "";
    const reader = response.body.getReader();
    const decoder = new TextDecoder();
    let total = 0, text = "", truncated = false;
    try {
      for (;;) {
        const part = await reader.read();
        if (part.done) break;
        const available = responseLimit - total;
        if (part.value.length > available) {
          text += decoder.decode(part.value.subarray(0, available), {stream:true});
          truncated = true;
          await reader.cancel();
          break;
        }
        total += part.value.length;
        text += decoder.decode(part.value, {stream:true});
      }
      text += decoder.decode();
      return text + (truncated ? "\n[response display limit reached]" : "");
    } finally {
      reader.releaseLock();
    }
  }
  for (const form of document.querySelectorAll('.request-form')) {
    form.addEventListener('submit', async event => {
      event.preventDefault();
      const output = form.querySelector('.request-result');
      const button = form.querySelector('button');
      output.hidden = false;
      output.textContent = 'Sending…';
      button.disabled = true;
      const controller = new AbortController();
      const timeout = setTimeout(() => controller.abort(), 10000);
      try {
        let path = form.dataset.path;
        const query = new URLSearchParams();
        const headers = new Headers();
        for (const input of form.querySelectorAll('input[data-location]')) {
          const name = input.dataset.name;
          const value = input.value;
          if (input.dataset.location === 'path') {
            if (value === '.' || value === '..') throw new Error('Invalid path segment');
            path = path.replaceAll('{' + name + '}', encodeURIComponent(value));
          } else if (value !== '' || input.required) {
            if (input.dataset.location === 'query') query.append(name, value);
            if (input.dataset.location === 'header') headers.set(name, value);
          }
        }
        if (!path.startsWith('/') || path.startsWith('//') || /[{}\\?#]/.test(path))
          throw new Error('A registered local path is required');
        const url = new URL(path, window.location.origin);
        if (url.origin !== window.location.origin) throw new Error('The request must stay on this origin');
        url.search = query.toString();
        const bodyInput = form.querySelector('[data-body]');
        const init = {method:form.dataset.method,headers,signal:controller.signal,credentials:'same-origin',redirect:'error'};
        if (bodyInput && bodyInput.value !== '') {
          JSON.parse(bodyInput.value);
          headers.set('Content-Type','application/json');
          init.body = bodyInput.value;
        }
        const response = await fetch(url,init);
        const content = await readResponse(response);
        output.textContent = response.status + ' ' + response.statusText + '\n' + content;
      } catch (error) {
        output.textContent = error.message || 'Request failed';
      } finally {
        clearTimeout(timeout);
        button.disabled = false;
      }
    });
  }
})();
</script></main></body></html>
)HTML";

// Construct an owning HTTP response from the rendered UTF-8 page.
cx::http::Response html_response(const std::string& page) {
    cx::http::Response response;
    const auto bytes=std::as_bytes(std::span<const char>(page.data(),page.size()));
    response.body.assign(bytes.begin(),bytes.end());
    (void)response.headers.set("Content-Type","text/html; charset=utf-8");
    (void)response.headers.set("X-Content-Type-Options","nosniff");
    return response;
}

} // namespace

std::string render_docs_page(std::span<const RouteSpec> routes,
                             const OpenApiInfo& info,bool link_openapi,bool interactive_requests) {
    DocsPageOptions options;
    if(link_openapi) options.openapi_path="/openapi.json";
    options.interactive_requests=interactive_requests;
    return render_docs_page(routes,info,options);
}

std::string render_docs_page(std::span<const RouteSpec> routes,const OpenApiInfo& info,
                             const DocsPageOptions& options) {
    if(options.openapi_path && !local_document_path(*options.openapi_path))
        throw std::invalid_argument("OpenAPI link must be a local absolute path");
    std::string out(page_start);
    out += html_text(info.title);
    out += page_style;
    out += "<header class=\"masthead\"><div class=\"eyebrow\">cx-api / reference</div><h1>";
    out += html_text(info.title);
    out += "</h1><span class=\"version\">";
    out += html_text(info.version);
    out += "</span>";
    if(!info.description.empty()) {
        out += "<p class=\"description\">";
        out += html_text(info.description);
        out += "</p>";
    }
    if(options.openapi_path)
        out += "<p><a href=\""+html_text(*options.openapi_path)+"\">OpenAPI JSON</a></p>";
    out += "</header><div class=\"toolbar\"><label class=\"search-label\" for=\"search\">"
           "Search operations<input id=\"search\" type=\"search\" placeholder=\"Path, name or metadata\"></label>"
           "<label for=\"method-filter\">Method<select id=\"method-filter\"><option value=\"\">All methods</option>"
           "</select></label></div><p class=\"count\" id=\"count\" aria-live=\"polite\">";
    const auto count=std::count_if(routes.begin(),routes.end(),[](const auto& route) {
        return route.include_in_schema;
    });
    out += std::to_string(count);
    out += " operations</p><div id=\"operations\">\n";
    for(const auto& route:routes)
        if(route.include_in_schema) operation(out,route,options.interactive_requests);
    out += page_end;
    return out;
}

std::expected<void,AppError> mount_docs(App& app,OpenApiInfo info,bool link_openapi,bool interactive_requests) {
    DocsPageOptions options;
    if(link_openapi) options.openapi_path="/openapi.json";
    options.interactive_requests=interactive_requests;
    return mount_docs(app,std::move(info),std::move(options));
}

std::expected<void,AppError> mount_docs(App& app,OpenApiInfo info,DocsPageOptions options) {
    if(!local_document_path(options.path) ||
       (options.openapi_path && !local_document_path(*options.openapi_path)))
        return std::unexpected(AppError{AppErrorCode::invalid_metadata,"Documentation paths must be local absolute paths",{}});
    auto page=render_docs_page(app.routes(),info,options);
    RouteSpec spec;
    spec.method="GET";
    spec.path=std::move(options.path);
    spec.include_in_schema=false;
    spec.operation_id="api_docs";
    spec.summary="API reference";
    spec.responses.push_back(ResponseSpec{200,"HTML documentation",std::nullopt});
    return app.add(std::move(spec),[page=std::move(page)](const RequestContext&) {
        return html_response(page);
    });
}

} // namespace cx::api
