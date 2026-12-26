#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure inert selected-install receipt observer checks only."""
from copy import deepcopy
import json
from pathlib import Path
import tempfile
import unittest

from s29_native_cps_install_observe import DESCRIPTOR,HEADER,ARCHIVE,RECEIPT,installed_observation


class InstallGate(unittest.TestCase):
    def test_actual_scope_shape_and_exact_files_not_fake_material_proof(self):
        # Inert bytes exercise file-preservation checks only. No source
        # compiler/link or archive parser is invoked by this pure unit.
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);source=root/"source";dest=root/"installed"
            descriptor={"cps_version":"0.15","name":"Choice","version":"1.0.0",
                        "cps_path":"@prefix@/lib/cps/Choice","components":{"api":{},"headers":{}}}
            materials={DESCRIPTOR:json.dumps(descriptor).encode(),HEADER:b"inert header",ARCHIVE:b"inert bytes"}
            for prefix in (source,dest):
                for path,data in materials.items():
                    out=prefix/path;out.parent.mkdir(parents=True,exist_ok=True);out.write_bytes(data)
            files=[{"path":path.as_posix(),"kind":kind,"bytes":len(materials[path])}
                   for path,kind in sorted(((DESCRIPTOR,"descriptor"),(HEADER,"header"),(ARCHIVE,"archive")))]
            receipt={"format":"cx-native-cps-install/1","materialScope":"native-cps-installed-v1",
                     "target":"linux-x64","package":"Choice","version":"1.0.0",
                     "descriptor":DESCRIPTOR.as_posix(),"selected":[{"component":"api","configuration":"Release"},
                     {"component":"headers","configuration":"Release"}],"files":files}
            (dest/RECEIPT).write_text(json.dumps(receipt))
            size=len(materials[HEADER])+len(materials[ARCHIVE])
            observed={**receipt,"prefix":str(dest),"status":"unchanged","materialized":True,"consumptionAllowed":True,"bodySafety":"unproved",
                      "work":{"materialFiles":2,"materialBytes":size,"comparedFiles":2,"comparedBytes":size,
                              "copiedFiles":0,"copiedBytes":0,"reusedFiles":2,"publicationCount":0}}
            self.assertEqual(installed_observation(observed,source,dest,"1.0.0","unchanged",0,2,0)["receipt"],receipt)
            for mutation in (lambda r:r["work"].update(copiedFiles=1),
                             lambda r:r.update(materialScope="wrong"),
                             lambda r:r["selected"].append({"component":"extra","configuration":"Release"}),
                             lambda r:r["files"][0].update(bytes=999)):
                bad=deepcopy(observed);mutation(bad)
                with self.assertRaises(AssertionError):installed_observation(bad,source,dest,"1.0.0","unchanged",0,2,0)
            (dest/HEADER).write_bytes(b"changed bytes")
            with self.assertRaises(AssertionError):
                installed_observation(observed,source,dest,"1.0.0","unchanged",0,2,0)


if __name__=="__main__":unittest.main()
