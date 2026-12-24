# GPUI owned image

The optional native example decodes an embedded AssetPack PPM into an OwnedImage,
then destroys the pack. The normal View/ElementTree/Scene continues to own the
decoded pixels. Space cycles contain/cover/stretch, Delete removes the image
and Enter loads a fresh asset allocation.

The existing D2D/X11/GLX renderer consumes that Scene and the same ImageStore.
GLX releases a retired texture in its next normal frame. No external image or
filesystem access is used by the example.

The source and CMake target were registered without compilation or execution.
