#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure optional component and installer trace guards; no fake actual proof."""
from pathlib import Path
import unittest

from s15_native_sdk_layout import MODULE_BMI,MODULE_OBJECT
from s27_native_sdk_assembly_observe import optional_paths,install_trace


class AssemblyGuards(unittest.TestCase):
    def test_unselected_optional_component_is_not_opened(self):
        root=Path("/sdk")
        empty=[{"opened":["/sdk/share/cxc/sdk.json"]}]
        self.assertEqual(optional_paths(empty,root,False),[])
        actual=[{"opened":[str(root/MODULE_BMI),str(root/MODULE_OBJECT)]}]
        self.assertEqual(len(optional_paths(actual,root,True)),2)
        with self.assertRaises(AssertionError):optional_paths(actual,root,False)
        with self.assertRaises(AssertionError):optional_paths(actual[:0],root,True)
        with self.assertRaises(AssertionError):optional_paths([{"opened":[str(root/MODULE_BMI)]}],root,True)

    def test_install_process_scope(self):
        root=Path("/task/installed")
        stage=root.parent/".cxc-native-sdk-123"
        installer=Path("/producer/sdk/install_native_minimal.py")
        raw=Path("/producer/cxc")
        exe=str(stage/"bin/cxc")
        common=[exe,"--backend=native","--compile-device=cpu","-c"]
        core=[{"exe":exe,"argv":[*common,str(installer.parent/"runtime"/(name+".cpp")),
                                "-o",str(stage/"build"/(name+".obj"))]} for name in ("memory","string")]
        self.assertEqual(install_trace(core,installer,raw,root,root.parent,False)["runtimeCompiles"],2)
        module={"exe":exe,"argv":[*common,"--strict","--module-provider=cx.sdk","-std=c++23",
                str(installer.parent/"native-minimal/modules/cx.sdk.cppm"),"-o",str(stage/MODULE_OBJECT),
                "--module-bmi="+str(stage/MODULE_BMI),"--module-facts="+str(stage/"build/module.json"),
                "--safety-report="+str(stage/"build/module.jsonl")]}
        self.assertEqual(install_trace(core+[module],installer,raw,root,root.parent,True)["moduleProviderCompiles"],1)
        with self.assertRaises(AssertionError):install_trace(core+[module],installer,raw,root,root.parent,False)
        bad={**module,"argv":[a.replace(str(stage/MODULE_BMI),"/other/module.bmi") for a in module["argv"]]}
        with self.assertRaises(AssertionError):install_trace(core+[bad],installer,raw,root,root.parent,True)


if __name__=="__main__":unittest.main()
