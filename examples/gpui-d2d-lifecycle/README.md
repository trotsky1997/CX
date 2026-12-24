# Direct2D frame and resource lifecycle

The Windows cx-gpui-d2d-lifecycle-example uses the real Window, View, owned
image Scene and Direct2D/DirectWrite renderer. Space or the Recreate button
discards the native target. The next ordinary Scene submission recreates it,
including actual text, image upload and nested clips from retained CPU data.

The example displays the renderer's actual target generation. It consumes
reported logical viewport dimensions and scale from both resize and DPI
events. It does not change process DPI awareness or install graphics hooks.
The renderer handles a transient D2D target-loss result with at most one
complete Scene replay, and reports persistent failure through its normal error.

The example and optional native unit source were written without building,
opening windows, rendering frames or executing tests in this session.
