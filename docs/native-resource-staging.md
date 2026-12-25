# Native application resource staging

An application opts into one caller-owned managed resource directory with:

    [native.resource-stage]
    directory = "resources"

The canonical field is native.resourceStage. An omitted directory uses
resources. The directory must be a portable relative child path beside that
application's actual executable. Absolute paths, empty names and parent/dot
segments are rejected. A library cannot declare application resource staging.
Two applications cannot claim the same or nested managed directories.

The existing native.resource-outputs declarations still describe each source:

    [[native.resource-outputs]]
    package = "my-application"
    resource = "themes/default.json"
    kind = "gpui-theme"
    path = "assets/theme.json"

Resource source paths retain the existing node source-directory base. The
ordinary app stage includes the app and its target dependency closure, excluding
host tools and unrelated nodes. A generator reference is provenance for an
already-declared resource; the existing authorized generator pipeline remains
responsible for creating that file. Staging never executes its recipe.

Declared resource identifiers become paths within the managed directory.
Identifiers from different packages therefore must not collide. Case-folded
duplicates and file/directory prefix collisions produce an explicit staging
error rather than selecting one package's bytes.

The normal native build links first and then calls stage_native_app_resources.
All selected sources must be ordinary files within the explicit workspace.
Source and destination ancestry does not traverse symlinks or Windows reparse
points. Staging prepares all declared bytes in a fresh sibling before replacing
that app's managed directory. The old directory stays in place on copy failure.
The managed directory is wholly owned by this declaration: a successful replace
removes obsolete files from its previous version. Keep other app data elsewhere.
The operation is per application; separate applications are not committed as a
single transaction.

cx project plan exposes resourceStaging requests in awaiting-linked-output state without
copying. Syntax checks and analysis-only commands never stage resources; normal build, run and other
linked app paths stage after linking. The build summary and cx-build-artifacts/1
include the actual owning resourceStaging report, and the matching app artifact
carries its stage. Copies retain consumer, package, kind, generator, source,
destination and copied state. A staging failure carries the partial report in
the normal Failure evidence and fails the command rather than claiming success.

The public stage_native_resources(plan, explicit_directory) remains available
for an explicitly selected owning directory and all declared Plan resources.
The normal application API uses the narrower target dependency closure. Neither
API claims resource freshness through a digest or cache identity.

The cx-gpui-native-resources workspace application uses this normal path. With
no explicit file argument it opens resources/themes/default.json beside its
own executable; a supplied theme path still selects the caller's local file.
Use --headless to compose its regular GPUI Scene without opening a window.
The source example, staging unit source and registrations were authored without
running a build, test or application. The existing binary-only pack operation
does not acquire a resource bundle format through this feature.
