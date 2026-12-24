#include "renderer.hpp"

#include <X11/Xlib.h>
#include <GL/gl.h>
#include <GL/glx.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace cx::gpui {
struct Renderer::Impl {
    NativeWindow native{};
    Display* display{};
    ::Window window{};
    GLXContext context{};
    unsigned width{}, height{};
    GLuint fontBase{};
    std::unordered_map<std::uint64_t, GLuint> textures;

    ~Impl() {
        if (!display || !context) return;
        glXMakeCurrent(display, window, context);
        for (const auto& entry : textures) glDeleteTextures(1, &entry.second);
        if (fontBase) glDeleteLists(fontBase, 256);
        glXMakeCurrent(display, None, nullptr);
        glXDestroyContext(display, context);
    }

    bool current(std::string& error) {
        if (glXMakeCurrent(display, window, context)) return true;
        error = "glXMakeCurrent failed for borrowed X11 window";
        return false;
    }
};

namespace {
struct Box { int x, y, w, h; };

int px(float v, float scale) {
    if (!std::isfinite(v)) return 0;
    return static_cast<int>(std::clamp(std::floor(double(v) * scale + .5),
        double(std::numeric_limits<int>::min()/2), double(std::numeric_limits<int>::max()/2)));
}
int extent(float v, float scale) {
    if (!std::isfinite(v) || v <= 0 || scale <= 0) return 0;
    return static_cast<int>(std::min(32768.0, std::ceil(double(v) * scale)));
}
Box intersect(Box a, Box b) {
    int l=std::max(a.x,b.x), t=std::max(a.y,b.y);
    int r=std::min(a.x+a.w,b.x+b.w), d=std::min(a.y+a.h,b.y+b.h);
    return {l,t,std::max(0,r-l),std::max(0,d-t)};
}
void scissor(Box b, unsigned height) {
    glScissor(b.x, static_cast<int>(height)-b.y-b.h, b.w, b.h);
}
void rounded(Rect r, float radius, Color c, float scale) {
    const float x=r.x*scale, y=r.y*scale, w=r.width*scale, h=r.height*scale;
    if (w<=0 || h<=0) return;
    glColor4ub(c.r,c.g,c.b,c.a);
    const float rad=std::clamp(radius*scale,0.0f,std::min(w,h)*.5f);
    if (rad==0) {
        glBegin(GL_QUADS); glVertex2f(x,y); glVertex2f(x+w,y); glVertex2f(x+w,y+h); glVertex2f(x,y+h); glEnd();
        return;
    }
    glBegin(GL_POLYGON);
    for (int corner=0; corner<4; ++corner) {
        const float cx=x+(corner==0||corner==3 ? rad : w-rad);
        const float cy=y+(corner<2 ? rad : h-rad);
        const float start=float(corner)*90.0f-180.0f;
        for (int i=0;i<=6;++i) {
            const float a=(start+float(i)*15.0f)*0.01745329252f;
            glVertex2f(cx+rad*std::cos(a),cy+rad*std::sin(a));
        }
    }
    glEnd();
}
bool supported_text(const DrawText& t, std::string& error) {
    if (!std::isfinite(t.size) || t.size<=0) { error="GLX text size must be finite and positive"; return false; }
    for (unsigned char ch : t.text) if (ch<32 || ch>126) {
        error="GLX text supports printable ASCII bytes only (U+0020 through U+007E)";
        return false;
    }
    return true;
}
}

Renderer::Renderer(std::unique_ptr<Impl> p) : impl_(std::move(p)) {}
Renderer::Renderer(Renderer&&) noexcept = default;
Renderer& Renderer::operator=(Renderer&&) noexcept = default;
Renderer::~Renderer() = default;

std::unique_ptr<Renderer> Renderer::open(NativeWindow native, std::string& error) {
    error.clear();
    if (!native.display || !native.handle) { error="invalid borrowed X11 window"; return {}; }
    auto p=std::make_unique<Impl>();
    p->native=native; p->display=static_cast<Display*>(native.display); p->window=static_cast<::Window>(native.handle);
    XWindowAttributes attrs{};
    if (!XGetWindowAttributes(p->display,p->window,&attrs)) { error="XGetWindowAttributes failed"; return {}; }
    XVisualInfo query{}; query.visualid=XVisualIDFromVisual(attrs.visual);
    int count=0; XVisualInfo* visual=XGetVisualInfo(p->display,VisualIDMask,&query,&count);
    if (!visual || count==0) { if(visual) XFree(visual); error="cannot inspect borrowed window visual"; return {}; }
    p->context=glXCreateContext(p->display,visual,nullptr,True);
    XFree(visual);
    if (!p->context) { error="GLX could not create a context for the borrowed window visual"; return {}; }
    if (!p->current(error)) return {};
    p->fontBase=glGenLists(256);
    if (!p->fontBase) { error="glGenLists failed for X core font display lists"; return {}; }
    Font font=XLoadFont(p->display,"fixed");
    if (!font) { error="X core font 'fixed' is unavailable"; return {}; }
    glXUseXFont(font,0,256,p->fontBase);
    XUnloadFont(p->display,font);
    return std::unique_ptr<Renderer>(new Renderer(std::move(p)));
}

bool Renderer::render(const Scene& scene,const ImageStore& images,Size size,const RenderOptions& options,std::string& error) {
    error.clear();
    if (!impl_ || !scene.complete()) { error="invalid renderer or unbalanced clip stack"; return false; }
    if(scene.owned_image_store() && scene.owned_image_store()!=&images) {
        error="scene owns images from another ImageStore"; return false;
    }
    for (const auto& command:scene.commands())
        if (const auto* t=std::get_if<DrawText>(&command); t && !supported_text(*t,error)) return false;
    auto& p=*impl_;
    if (!p.current(error)) return false;
    // Retired entries release their real GL texture on the owner context in
    // the next normal frame, independently of renderer destruction.
    for(auto texture=p.textures.begin();texture!=p.textures.end();) {
        if(images.find(texture->first)) { ++texture; continue; }
        glDeleteTextures(1,&texture->second);
        texture=p.textures.erase(texture);
    }
    const float scale=std::isfinite(options.scale)&&options.scale>0?options.scale:1.0f;
    const unsigned w=static_cast<unsigned>(std::max(1,extent(size.width,scale)));
    const unsigned h=static_cast<unsigned>(std::max(1,extent(size.height,scale)));
    p.width=w; p.height=h;
    glViewport(0,0,w,h);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0,w,h,0,-1,1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_TEXTURE_2D); glDisable(GL_SCISSOR_TEST);
    glClearColor(options.background.r/255.f,options.background.g/255.f,options.background.b/255.f,options.background.a/255.f);
    glClear(GL_COLOR_BUFFER_BIT);
    std::vector<Box> clips{{0,0,static_cast<int>(w),static_cast<int>(h)}};
    for (const auto& command:scene.commands()) {
        if (const auto* c=std::get_if<PushClip>(&command)) {
            Box b{px(c->bounds.x,scale),px(c->bounds.y,scale),extent(c->bounds.width,scale),extent(c->bounds.height,scale)};
            clips.push_back(intersect(clips.back(),b)); glEnable(GL_SCISSOR_TEST); scissor(clips.back(),h);
        } else if (std::holds_alternative<PopClip>(command)) {
            if(clips.size()>1) clips.pop_back();
            if(clips.size()==1) glDisable(GL_SCISSOR_TEST); else scissor(clips.back(),h);
        } else if (const auto* r=std::get_if<DrawRect>(&command)) {
            glDisable(GL_TEXTURE_2D); rounded(r->bounds,r->radius,r->color,scale);
        } else if (const auto* t=std::get_if<DrawText>(&command)) {
            glDisable(GL_TEXTURE_2D); glColor4ub(t->color.r,t->color.g,t->color.b,t->color.a);
            glPushMatrix(); const float s=t->size*scale/14.0f; glTranslatef(t->position.x*scale,t->position.y*scale,0); glScalef(s,s,1);
            glListBase(p.fontBase); glCallLists(static_cast<GLsizei>(t->text.size()),GL_UNSIGNED_BYTE,t->text.data()); glPopMatrix();
        } else if (const auto* d=std::get_if<DrawImage>(&command)) {
            const Image* image=images.find(d->image);
            if(!image || !image->width || !image->height || image->rgba.size()!=std::size_t(image->width)*image->height*4) continue;
            GLuint& tex=p.textures[d->image];
            if(!tex) {
                glGenTextures(1,&tex);
                if(!tex) {
                    p.textures.erase(d->image);
                    error="glGenTextures failed for GPUI image"; return false;
                }
            }
            glBindTexture(GL_TEXTURE_2D,tex); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glPixelStorei(GL_UNPACK_ALIGNMENT,1); glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,image->width,image->height,0,GL_RGBA,GL_UNSIGNED_BYTE,image->rgba.data());
            glEnable(GL_TEXTURE_2D); const float alpha=std::clamp(std::isfinite(d->opacity)?d->opacity:0.0f,0.0f,1.0f); glColor4f(1,1,1,alpha);
            const float x=d->bounds.x*scale,y=d->bounds.y*scale,ww=d->bounds.width*scale,hh=d->bounds.height*scale;
            glBegin(GL_QUADS); glTexCoord2f(0,1);glVertex2f(x,y); glTexCoord2f(1,1);glVertex2f(x+ww,y); glTexCoord2f(1,0);glVertex2f(x+ww,y+hh); glTexCoord2f(0,0);glVertex2f(x,y+hh); glEnd();
        }
    }
    glDisable(GL_SCISSOR_TEST); glDisable(GL_TEXTURE_2D);
    if(glGetError()!=GL_NO_ERROR) { error="OpenGL error while drawing GPUI scene"; return false; }
    glXSwapBuffers(p.display,p.window);
    return true;
}
std::string_view Renderer::backend_name() const noexcept { return "x11-glx-legacy"; }
std::size_t Renderer::resident_image_count() const noexcept { return impl_?impl_->textures.size():0; }
std::optional<RendererResourceState> Renderer::resource_state() const noexcept { return {}; }
bool Renderer::discard_resources(std::string& error) { error="Explicit D2D target discard is unavailable on the GLX backend"; return false; }
} // namespace cx::gpui
