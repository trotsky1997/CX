# Owning image elements and renderer retirement

OwnedImage owns a shared allocation in ImageStore. create copies caller RGBA8
pixels, from_encoded consumes the existing bounded decoder, and from_asset uses
AssetPack::install_image. Destroying encoded input or the pack does not release
the owned pixels. OwnedImageElement is a normal styled Element with contain,
cover and stretch fit, finite opacity and Image accessibility metadata.
ImageView is a ready Render model; programmatic changes explicitly notify.

The allocation pins its ImageStore entry. erase rejects a pinned entry; clear
removes unleased entries and retains live owned images. The final caller,
ElementTree or Scene owner unpins and erases the image, returning its byte
budget. Store copies are independent pixel snapshots with no copied ownership
pins; replacing a store that still has leases is rejected. Ownership and store
mutation belong to the UI owner thread.

Painting uses Scene::image_owned, which retains the allocation and its store in
the command snapshot. Copied Scenes share that ownership. Scene::clear or
destruction releases only that Scene's leases. ElementTree's existing
transactional Scene paint also carries the resource ownership, so failed
painting does not alter the destination frame.

The normal Renderer API consumes one ImageStore per frame. An owning Scene is
bound to that store, and a mixed-store paint or renderer argument is rejected
before drawing. Existing raw image IDs remain usable with the existing API.
Share one store when composing owning images in the same frame.

Contain centers the complete image, cover centers a larger image under the
element's actual clip, and stretch fills the assigned bounds. The existing
renderer clip/scale paths consume these real DrawImage commands. This adds no
image file access, platform backend or texture-upload caching strategy.

GLX now deletes retired store entries' actual texture objects at the beginning
of the next normal frame on its current context. Renderer destruction still
releases all remaining textures. resident_image_count reports allocations kept
across frames; D2D/X11 return zero because their image draw objects are
synchronous temporaries. No driver-internal resource accounting is claimed.

tests/gpui_owned_image_element.cpp contains pixel-budget/lease/Scene-copy
lifetime, pack ownership, fit/clip/opacity, wrong-store and transactional
failure, independent store copies, AX and ready View replacement source.
The existing optional GLX unit source also draws an owned image, drops its
last Scene lease and consumes the next normal retirement frame. The native
gpui-owned-image example demonstrates remove/reload through normal input.
No compilation, test or native application execution was performed.
