# SPDX-License-Identifier: Apache-2.0
"""Pure adapter contract only; not upstream acceptance."""
import copy
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from collect_view import adapt_collection

class Adapter(unittest.TestCase):
    def test_explicit_scope_not_false_full_coverage(self):
        path="ports/sample/vcpkg.json"
        coverage={"inputScopeOnly":True,"completeForInput":True,"scope":"local","records":1}
        report={"format":"cx-catalog-view/1","manifest":{"snapshotId":"source-test",
          "sources":[{"id":"vcpkg-local","provider":"vcpkg","registry":"local","snapshot":{"identity":"source-test"},"coverage":coverage}]},
          "coverage":coverage,"records":[{"id":"sample","identity":{"provider":"vcpkg","registry":"local"},
          "capability":"metadata-only","observed":{"snapshot":"source-test","sourcePath":path,"resolverAuthorized":False}}]}
        kwargs={"scope":path,"revision":"source-test","documents":{path:"https://example.invalid/manifest"},
          "origin":"test-only","license_url":"test-only"}
        result=adapt_collection(report,**kwargs)
        self.assertEqual(result["manifest"]["sources"][0]["coverage"]["status"],"partial")
        self.assertFalse(result["manifest"]["sources"][0]["coverage"]["complete"])
        self.assertTrue(result["manifest"]["sources"][0]["coverage"]["completeForInput"])
        self.assertEqual(result["records"][0]["sourceIds"],[result["manifest"]["sources"][0]["id"]])
        for key,value in (("sourcePath","wrong"),("snapshot","wrong"),("resolverAuthorized",True)):
            bad=copy.deepcopy(report);bad["records"][0]["observed"][key]=value
            with self.assertRaises(ValueError): adapt_collection(bad,**kwargs)

if __name__=="__main__": unittest.main()
