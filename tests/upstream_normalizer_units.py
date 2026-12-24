import unittest

from api.tools.upstream_normalizer import (
    classify_material,
    detect_origin,
    extract_lock_compatibility,
    normalize_conditional_dependencies,
    normalize_record,
    normalize_version,
)


class UpstreamNormalizerUnitTests(unittest.TestCase):
    def test_provider_qualified_identity_is_preserved(self):
        result = normalize_record(
            {
                "name": "zlib",
                "version": "1.3.1",
                "provider": "vcpkg",
                "registry": "company-vcpkg",
                "locator": "ports/zlib",
                "url": "https://example.invalid/zlib.tar.gz",
            }
        )

        package = result["packageRecord"]
        self.assertEqual(package["name"], "zlib")
        self.assertEqual(package["provider"], "vcpkg")
        self.assertEqual(package["registry"], "company-vcpkg")
        self.assertEqual(package["locator"], "ports/zlib")
        self.assertEqual(result["normalizedRecord"]["provenance"]["provider"], "vcpkg")

    def test_raw_version_and_revision_spellings_are_retained(self):
        result = normalize_record(
            {
                "name": "libsample",
                "provider": "conan",
                "version": "v1.2.3+build.7",
                "revision": "RCP_ABC-9",
                "url": "https://example.invalid/libsample.tar.gz",
            }
        )

        normalized = result["normalizedRecord"]
        self.assertEqual(normalized["versionInfo"]["raw"], "v1.2.3+build.7")
        self.assertEqual(normalized["versionInfo"]["canonical"], "1.2.3+build.7")
        self.assertEqual(normalized["versionInfo"]["revision"], "RCP_ABC-9")
        self.assertEqual(normalized["provenance"]["rawVersion"], "v1.2.3+build.7")

    def test_conditional_dependencies_keep_roles_features_and_predicates(self):
        dependencies = normalize_conditional_dependencies(
            {
                "dependencies": [
                    {
                        "name": "runtime-lib",
                        "version": "^2.1",
                        "condition": {"os": ["Win32"], "features": ["tls"]},
                        "features": ["http2"],
                    }
                ],
                "build_requires": ["cmake >=3.20"],
                "test_requires": ["doctest"],
                "optionalDependencies": {"codec": "1.4"},
            },
            provider="spack",
        )

        by_name = {dependency["name"]: dependency for dependency in dependencies}
        self.assertEqual(set(by_name), {"runtime-lib", "cmake", "doctest", "codec"})
        runtime = by_name["runtime-lib"]
        self.assertEqual(runtime["scope"], "runtime")
        self.assertEqual(runtime["features"], ["http2"])
        self.assertEqual(runtime["condition"]["os"], ["windows"])
        self.assertEqual(runtime["condition"]["features"], ["tls"])
        self.assertEqual(by_name["cmake"]["scope"], "build")
        self.assertEqual(by_name["doctest"]["scope"], "test")
        self.assertEqual(by_name["codec"]["scope"], "runtime")
        self.assertTrue(by_name["codec"]["optional"])

    def test_feature_gated_dependency_is_optional_and_metadata_only(self):
        dependencies = normalize_conditional_dependencies(
            {
                "features": {
                    "gui": {"dependencies": ["window-system"]},
                }
            },
            provider="conan",
        )

        self.assertEqual(len(dependencies), 1)
        self.assertTrue(dependencies[0]["optional"])
        self.assertEqual(dependencies[0]["condition"]["kind"], "predicate")
        self.assertEqual(dependencies[0]["condition"]["features"], ["gui"])
        self.assertEqual(
            classify_material({"name": "index-only", "metadataOnly": True})[:2],
            ("metadata-only", "metadata-only"),
        )
        self.assertEqual(
            classify_material({"name": "index-only"})[2],
            ["missing-consumable-material"],
        )

    def test_lock_compatibility_metadata_is_extracted_explicitly(self):
        record = {
            "name": "libsample",
            "provider": "conan",
            "version": "1.2.3",
            "lock": {
                "format": "conan-lock/2",
                "resolvedVersion": "1.2.3#RCP_ABC",
                "revision": "RCP_ABC",
                "packageId": "libsample/1.2.3:abc123",
                "integrity": "sha256:opaque-lock-token",
            },
        }

        info = extract_lock_compatibility(record)
        self.assertTrue(info["compatible"])
        self.assertTrue(info["pinned"])
        self.assertEqual(info["pinKind"], "digest")
        self.assertEqual(info["resolvedVersion"], "1.2.3#RCP_ABC")
        self.assertEqual(info["revision"], "RCP_ABC")
        self.assertEqual(info["packageId"], "libsample/1.2.3:abc123")
        self.assertEqual(info["integrity"], "sha256:opaque-lock-token")
        self.assertEqual(info["lockfileFormat"], "conan-lock/2")

        bundle = normalize_record(record, preserve_lock_pins=True)
        self.assertEqual(bundle["packageRecord"]["version"], "1.2.3")
        self.assertEqual(bundle["normalizedRecord"]["lock"]["resolvedVersion"], "1.2.3#RCP_ABC")

    def test_equal_names_from_different_providers_remain_distinct(self):
        records = [
            {
                "name": "fmt",
                "version": "10.2.1",
                "provider": "vcpkg",
                "registry": "community",
                "url": "https://example.invalid/vcpkg/fmt.tar.gz",
            },
            {
                "name": "fmt",
                "version": "10.2.1",
                "provider": "conan",
                "registry": "conancenter",
                "url": "https://example.invalid/conan/fmt.tar.gz",
            },
        ]
        bundles = [normalize_record(record) for record in records]
        identities = {
            (bundle["packageRecord"]["name"], bundle["packageRecord"]["provider"], bundle["packageRecord"]["registry"])
            for bundle in bundles
        }

        self.assertEqual(
            identities,
            {("fmt", "vcpkg", "community"), ("fmt", "conan", "conancenter")},
        )
        self.assertEqual(len(identities), len(bundles))
        self.assertEqual(detect_origin(records[0])["collector"], "vcpkg")
        self.assertEqual(detect_origin(records[1])["collector"], "conan")

    def test_explicit_lock_and_native_origins_are_classified(self):
        lock_origin = detect_origin(
            {"name": "locked-lib", "format": "cx-lock/1", "provider": "conan"}
        )
        native_origin = detect_origin(
            {"name": "native-lib", "format": "cx-native/1", "provider": "cx"}
        )

        self.assertEqual(lock_origin["originKind"], "lockfile")
        self.assertEqual(native_origin["originKind"], "native")


if __name__ == "__main__":
    unittest.main()
