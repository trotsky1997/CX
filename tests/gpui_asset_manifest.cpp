// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/gpui/asset_manifest.hpp"

#include <cassert>
#include <string>
#include <vector>

using namespace cx::gpui;

int main() {
    AssetPack pack;
    assert(pack.add_text("fonts/body", "family=Inter;weight=400"));
    assert(pack.add_text("fonts/title", "family=Inter;weight=700"));
    assert(pack.add_text("shaders/panel", "program=panel;variant=flat"));
    assert(pack.add_text("ui/main", 
        "CXUI 1\r\n"
        "scene\tmain\tcaption\tbody\r\n"
        "scene\tmain\theading\ttitle\r\n"
        "scene\tmain\tpaint\tpanel\r\n"
        "scene\tdialog\tcaption\ttitle\r\n"
        "font\tbody\tfonts/body\r\n"
        "font\ttitle\tfonts/title\r\n"
        "shader\tpanel\tshaders/panel\r\n"));
    // Exercise the serialized pack reader and the ordinary manifest caller.
    const auto encoded = pack.write();
    auto restored = AssetPack::read(encoded);
    assert(restored);
    std::vector<ManifestError> errors;
    auto manifest = AssetManifest::load(*restored, "ui/main", errors);
    assert(manifest && errors.empty());
    const auto* body = manifest->scene_font("main", "caption");
    const auto* title = manifest->scene_font("main", "heading");
    assert(body && title && body->name == "body" && title->name == "title");
    assert(body->value == "family=Inter;weight=400");
    assert(title->value == "family=Inter;weight=700");
    assert(manifest->scene_font("dialog", "caption") == title);
    const auto* shader = manifest->scene_shader("main", "paint");
    assert(shader && shader->asset_name == "shaders/panel");
    assert(shader->value == "program=panel;variant=flat");
    assert(!manifest->scene_font("main", "paint"));
    assert(!manifest->scene_image("main", "caption"));
    assert(!manifest->resolve("missing", "caption"));

    // A scene command is appended only for a resolved font binding.
    Scene scene(4);
    assert(manifest->draw_text(scene, "main", "caption", Point{}, "Hello", Color{}, 14));
    assert(!manifest->draw_text(scene, "main", "paint", Point{}, "Hello", Color{}));
    assert(scene.commands().size() == 1);
    assert(std::holds_alternative<DrawText>(scene.commands()[0]));

    // A declared resource with missing material must fail the entire load.
    assert(pack.add_text("ui/missing", "CXUI 1\nfont\tbody\tfonts/absent\n"));
    assert(!AssetManifest::load(pack, "ui/missing", errors));
    assert(!errors.empty());
    assert(errors[0].message.find("fonts/absent") != std::string::npos);

    // Direct record inputs are suitable for an application model adapter.
    const std::vector<ManifestResource> resources{
        {ManifestResourceKind::font, "label", "fonts/body"},
        {ManifestResourceKind::shader, "surface", "shaders/panel"}
    };
    const std::vector<ManifestBinding> bindings{
        {"screen", "text", "label"}, {"screen", "fill", "surface"}
    };
    auto direct = AssetManifest::load(pack, resources, bindings, errors);
    assert(direct && errors.empty());
    assert(direct->scene_font("screen", "text"));
    assert(direct->scene_shader("screen", "fill"));
    auto duplicate = bindings;
    duplicate.push_back({"screen", "text", "surface"});
    assert(!AssetManifest::load(pack, resources, duplicate, errors));
    assert(!errors.empty());
    const std::vector<ManifestBinding> missing{{"screen", "text", "absent"}};
    assert(!AssetManifest::load(pack, resources, missing, errors));
    assert(!errors.empty());

    assert(AssetManifest::valid_name("images/icons/ok.png"));
    assert(!AssetManifest::valid_name("../secret"));
    assert(!AssetManifest::valid_name("images//icon"));
    assert(!AssetManifest::valid_name("C:\\assets\\icon"));
    assert(!AssetManifest::valid_name("images/./icon"));
    assert(!AssetManifest::valid_name(std::string(256, 'a')));
    assert(pack.add_text("ui/bad", "CXUI 1\nfont\tbad\t../fonts/body\n"));
    assert(!AssetManifest::load(pack, "ui/bad", errors));
    assert(!errors.empty());
    assert(pack.add_text("ui/version", "CXUI 2\n"));
    assert(!AssetManifest::load(pack, "ui/version", errors));
    assert(!errors.empty());
    return 0;
}
