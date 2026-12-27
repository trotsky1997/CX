#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""One ordinary Native compile-only probe of an original required CX formatter TU."""
import argparse,json,os,re,shutil,subprocess,time,tomllib
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler",type=Path,required=True)
    p.add_argument("--plan-observation",type=Path,required=True)
    p.add_argument("--directory",type=Path,required=True)
    p.add_argument("--strace",default="strace")
    p.add_argument("--unit",choices=("module-imports","cpp-layout","cpp-lexer","fmt-core","json-layout","cpp-contract-layout","initializer-layout","preprocessor-layout","include-sort","include-lexer-provider","include-diagnostic-provider","matching-cpp-layout","matching-preprocessor-layout","matching-module-imports","matching-cpp2-layout","matching-cpp2-contracts","matching-cpp2-imports","matching-cpp2-params","markdown-layout","cpp29-requires-layout","capnp-layout","toml-layout","current-module-imports","current-include-sort","current-preprocessor-layout","current-cpp-layout","current-cpp2-layout","current-lexer","current-cpp2-contracts","current-cpp2-imports","current-cpp2-params"),default="module-imports")
    p.add_argument("--core-observation",type=Path)
    p.add_argument("--lexer-observation",type=Path)
    p.add_argument("--include-observation",type=Path)
    p.add_argument("--matching-core-observation",type=Path)
    p.add_argument("--matching-cpp-observation",type=Path)
    p.add_argument("--matching-cpp2-observation",type=Path)
    p.add_argument("--current-sdk-receipt",type=Path,
                   help="Actual current accepted grouped receipt, SDK provenance only; historical core is demand context")
    p.add_argument("--current-consumer-observation",type=Path,action="append",default=[])
    p.add_argument("--current-core-observation",type=Path)
    a=p.parse_args()
    source=Path(__file__).resolve().parents[1];driver=a.compiler.resolve(strict=True)
    sdk=driver.parent.parent
    package="cx"
    stem={"module-imports":"cxfmt_module_imports","cpp-layout":"cxfmt_cpp","cpp-lexer":"cxfmt_lexer","fmt-core":"cxfmt","json-layout":"cxfmt_json_layout","cpp-contract-layout":"cxfmt_cpp_contract_layout","initializer-layout":"cxfmt_initializer_layout","preprocessor-layout":"cxfmt_preprocessor_layout","include-sort":"cxfmt_includes","include-lexer-provider":"cxfmt_lexer","include-diagnostic-provider":"cxfmt","matching-cpp-layout":"cxfmt_cpp","matching-preprocessor-layout":"cxfmt_preprocessor_layout","matching-module-imports":"cxfmt_module_imports","matching-cpp2-layout":"cxfmt_cpp2","matching-cpp2-contracts":"cxfmt_cpp2_contract_layout","matching-cpp2-imports":"cxfmt_cpp2_import_layout","matching-cpp2-params":"cxfmt_cpp2_parameter_modes","markdown-layout":"cxfmt_markdown",
          "cpp29-requires-layout":"cxfmt_cpp29_requires_groups","capnp-layout":"cxfmt_capnp","toml-layout":"cxfmt_toml",
          "current-module-imports":"cxfmt_module_imports","current-include-sort":"cxfmt_includes","current-preprocessor-layout":"cxfmt_preprocessor_layout","current-cpp-layout":"cxfmt_cpp","current-cpp2-layout":"cxfmt_cpp2",
          "current-lexer":"cxfmt_lexer","current-cpp2-contracts":"cxfmt_cpp2_contract_layout","current-cpp2-imports":"cxfmt_cpp2_import_layout","current-cpp2-params":"cxfmt_cpp2_parameter_modes"}[a.unit]
    relative="src/"+stem+".cpp"
    src=source/relative;manifest_path=source/"packages"/package/"cx.toml"
    assert src.is_file()
    current_selection=a.current_sdk_receipt is not None
    current_core=current_selection and a.unit=="fmt-core"
    current_direct=a.unit in ("current-module-imports","current-include-sort","current-preprocessor-layout","current-cpp-layout","current-cpp2-layout")
    current_transitive=a.unit in ("current-lexer","current-cpp2-contracts","current-cpp2-imports","current-cpp2-params")
    additional=current_direct or current_transitive or a.unit in ("markdown-layout","cpp29-requires-layout","capnp-layout","toml-layout")
    assert not additional or current_selection
    if current_selection:
        assert a.unit in ("json-layout","cpp-contract-layout","initializer-layout","fmt-core") or additional
        current_receipt=a.current_sdk_receipt.resolve(strict=True)
        current=json.loads(current_receipt.read_text())
        assert current["schema"]=="cx.strict.group-task.v1" and current["status"]=="verified-scoped"
        assert current["compilerExit"]==0 and current["scopedStrictAccepted"] is True
        assert current["compiler"]==str(driver) and current["selectedSdk"]==current["sdkRoot"]==str(sdk)
        assert current["sysroot"]==str(sdk/"sysroot")
        sdk_metadata=Path(current["raw"]["sdkStdout"]).resolve(strict=True)
        assert sdk_metadata==current_receipt.parent/"sdk.stdout"
        actual_sdk=json.loads(sdk_metadata.read_text())
        assert actual_sdk["schema"]=="cxc.native-sdk-discovery.v1" and actual_sdk["accepted"] is True
        assert actual_sdk["backend"]=="native" and actual_sdk["frontend"]=="CXCfronted"
        assert actual_sdk["profile"]=="native-freestanding-runtime" and actual_sdk["target"]=="linux-x64"
        assert actual_sdk["driver"]==str(driver) and actual_sdk["root"]==str(sdk)
        assert actual_sdk["sysroot"]==str(sdk/"sysroot")
    if current_core:
        assert src.stat().st_size==15174 and a.core_observation
        core_receipt=a.core_observation.resolve(strict=True)
        historical=json.loads(core_receipt.read_text())
        assert historical["scope"]=="matching-cxfmt-include-diagnostic-provider-ordinary-single-action-only"
        assert historical["exitCode"]==0 and len(historical["physicalProjectImports"])==12
        assert historical["argv"][0]!=str(driver) and f"--sysroot={sdk/'sysroot'}" not in historical["argv"]
        required={"_ZN2cx3fmt6detail11indentationERKNS0_5StyleEjj",
                  "_ZN2cx3fmt6detail10diagnosticESt17basic_string_viewIcSt11char_traitsIcEESsSsmm"}
        current_consumers={}
        for path in a.current_consumer_observation:
            path=path.resolve(strict=True);row=json.loads(path.read_text())
            assert row["scope"] in ("current-selected-cxfmt-json-layout-ordinary-single-action-only",
                                    "current-selected-cxfmt-cpp-contract-layout-ordinary-single-action-only",
                                    "current-selected-cxfmt-initializer-layout-ordinary-single-action-only")
            assert row["scope"] not in current_consumers
            assert row["exitCode"]==0 and row["typedAccepted"] and row["dependencyAccepted"]
            assert row["typedSafety"]=="ordinary-native" and row["nativeCompiles"]==1 and row["nativeLinks"]==0
            assert row["currentSdkReceipt"]==str(current_receipt) and row["argv"][0]==str(driver)
            assert f"--sysroot={sdk/'sysroot'}" in row["argv"]
            obj=Path(row["argv"][-1]).resolve(strict=True);assert obj.stat().st_size==row["objectBytes"]
            current_consumers[row["scope"]]=(path,row)
        assert len(current_consumers)==3
        demanded=set().union(*(set(r["physicalProjectImports"]) for _,r in current_consumers.values()))
        assert demanded==required,(demanded,required)
    if additional:
        assert src.stat().st_size=={"markdown-layout":5136,"cpp29-requires-layout":8824,
                                    "capnp-layout":8808,"toml-layout":11574,
                                    "current-module-imports":7765,"current-include-sort":5059,"current-preprocessor-layout":6416,"current-cpp-layout":20946,"current-cpp2-layout":15775,
                                    "current-lexer":12114,"current-cpp2-contracts":6216,"current-cpp2-imports":8155,"current-cpp2-params":7142}[a.unit]
        assert a.current_core_observation
        current_core_receipt=a.current_core_observation.resolve(strict=True)
        actual_core=json.loads(current_core_receipt.read_text())
        assert actual_core["scope"]=="current-selected-cxfmt-fmt-core-ordinary-single-action-only"
        assert actual_core["exitCode"]==0 and actual_core["typedAccepted"] and actual_core["dependencyAccepted"]
        assert actual_core["typedSafety"]=="ordinary-native" and actual_core["nativeCompiles"]==1 and actual_core["nativeLinks"]==0
        assert actual_core["currentSdkReceipt"]==str(current_receipt)
        assert actual_core["argv"][0]==str(driver) and f"--sysroot={sdk/'sysroot'}" in actual_core["argv"]
        assert Path(actual_core["argv"][-1]).resolve(strict=True).stat().st_size==actual_core["objectBytes"]
        expected_provider={
            "markdown-layout":"_ZN2cx3fmt15format_markdownESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleE",
            "cpp29-requires-layout":"_ZN2cx3fmt6detail28layout_cpp29_requires_groupsERNS1_6LayoutESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES7_",
            "capnp-layout":"_ZN2cx3fmt6detail12layout_capnpESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES5_",
            "toml-layout":"_ZN2cx3fmt6detail11layout_tomlESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES5_",
            "current-module-imports":"_ZN2cx3fmt6detail25format_module_import_gapsERNS1_6LayoutESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES7_",
            "current-include-sort":"_ZN2cx3fmt17plan_include_sortESt17basic_string_viewIcSt11char_traitsIcEESt8optionalINS0_9ByteRangeEE",
            "current-preprocessor-layout":"_ZN2cx3fmt24plan_preprocessor_layoutESt17basic_string_viewIcSt11char_traitsIcEENS0_8LanguageERKNS0_5StyleESt8optionalINS0_9ByteRangeEE",
            "current-cpp-layout":"_ZN2cx3fmt6detail10layout_cppESt17basic_string_viewIcSt11char_traitsIcEENS0_8LanguageERKNS0_5StyleES5_",
            "current-cpp2-layout":"_ZN2cx3fmt6detail11layout_cpp2ESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES5_",
            "current-lexer":"_ZN2cx3fmt6detail7lex_cppESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleE",
            "current-cpp2-contracts":"_ZN2cx3fmt6detail21layout_cpp2_contractsERNS1_6LayoutERKNS0_5StyleE",
            "current-cpp2-imports":"_ZN2cx3fmt6detail23format_cpp2_import_gapsERNS1_6LayoutERKNS0_5StyleESt17basic_string_viewIcSt11char_traitsIcEE",
            "current-cpp2-params":"_ZN2cx3fmt6detail25plan_cpp2_parameter_modesESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleE"}[a.unit]
        if current_transitive:
            # Exact current accepted consumer imports, not historical ABI.
            consumer_roles={'current-lexer': ('current-selected-cxfmt-include-sort-ordinary-single-action-only', 'current-selected-cxfmt-preprocessor-layout-ordinary-single-action-only', 'current-selected-cxfmt-cpp-layout-ordinary-single-action-only', 'current-selected-cxfmt-cpp2-layout-ordinary-single-action-only'), 'current-cpp2-contracts': ('current-selected-cxfmt-cpp2-layout-ordinary-single-action-only',), 'current-cpp2-imports': ('current-selected-cxfmt-cpp2-layout-ordinary-single-action-only',), 'current-cpp2-params': ('current-selected-cxfmt-cpp2-layout-ordinary-single-action-only',)}
            transitive_consumers={}
            for path in a.current_consumer_observation:
                path=path.resolve(strict=True);row=json.loads(path.read_text())
                assert row["scope"] in consumer_roles[a.unit] and row["scope"] not in transitive_consumers
                assert row["exitCode"]==0 and row["typedAccepted"] and row["dependencyAccepted"]
                assert row["typedSafety"]=="ordinary-native" and row["nativeCompiles"]==1 and row["nativeLinks"]==0 and not row["targetInvoked"]
                assert row["currentSdkReceipt"]==str(current_receipt) and row["currentCoreObservation"]==str(current_core_receipt)
                assert row["argv"][0]==str(driver) and f"--sysroot={sdk/'sysroot'}" in row["argv"]
                assert Path(row["argv"][-1]).resolve(strict=True).stat().st_size==row["objectBytes"]
                assert row["physicalCurrentProviderDefinition"][0][-1] in actual_core["physicalProjectImports"]
                assert expected_provider in row["physicalProjectImports"] and expected_provider in row["physicalImports"]
                transitive_consumers[row["scope"]]=path
            assert set(transitive_consumers)==set(consumer_roles[a.unit])
        else:
            assert expected_provider in actual_core["physicalProjectImports"] and expected_provider in actual_core["physicalImports"]
    if a.unit in ("matching-cpp-layout","matching-preprocessor-layout","matching-module-imports","matching-cpp2-layout","matching-cpp2-contracts","matching-cpp2-imports","matching-cpp2-params"):
        # Actual same-selected core, lexer and include-sort objects, not
        # earlier independent accepted objects from different SDKs.
        assert src.stat().st_size=={"matching-cpp-layout":20946,"matching-preprocessor-layout":6416,"matching-module-imports":7765,"matching-cpp2-layout":15775,"matching-cpp2-contracts":6216,"matching-cpp2-imports":8155,"matching-cpp2-params":7142}[a.unit]
        assert a.matching_core_observation
        matching_core_receipt=a.matching_core_observation.resolve(strict=True)
        matching_core=json.loads(matching_core_receipt.read_text())
        assert matching_core["scope"]=="matching-cxfmt-include-diagnostic-provider-ordinary-single-action-only"
        assert matching_core["action"]["source"]==str(source/"src/cxfmt.cpp") and matching_core["sourceBytes"]==15174
        assert (matching_core_receipt.parent/"cxfmt.o").stat().st_size==matching_core["objectBytes"]==190912
        lexer_receipt=Path(matching_core["retainedMatchingLexerObservation"]).resolve(strict=True)
        lexer=json.loads(lexer_receipt.read_text())
        assert lexer["scope"]=="matching-cxfmt-include-lexer-provider-ordinary-single-action-only"
        assert lexer["action"]["source"]==str(source/"src/cxfmt_lexer.cpp") and lexer["sourceBytes"]==12114
        assert (lexer_receipt.parent/"cxfmt_lexer.o").stat().st_size==lexer["objectBytes"]==116112
        consumer_receipt=Path(matching_core["retainedIncludeObservation"]).resolve(strict=True)
        consumer=json.loads(consumer_receipt.read_text())
        assert consumer["scope"]=="original-cxfmt-include-sort-ordinary-single-action-only"
        assert consumer["action"]["source"]==str(source/"src/cxfmt_includes.cpp") and consumer["sourceBytes"]==5059
        assert (consumer_receipt.parent/"cxfmt_includes.o").stat().st_size==consumer["objectBytes"]==99040
        assert Path(lexer["retainedIncludeObservation"]).resolve(strict=True)==consumer_receipt
        for retained in (matching_core,lexer,consumer):
            assert retained["argv"][0]==str(driver) and f"--sysroot={sdk/'sysroot'}" in retained["argv"]
            assert retained["exitCode"]==0 and retained["typedSafety"]=="ordinary-native"
            assert retained["nativeCompiles"]==1 and retained["nativeLinks"]==0 and not retained["targetInvoked"]
            assert retained["typedAccepted"] and retained["dependencyAccepted"]
        assert matching_core["sameSelectedCompilerAndSysroot"] and lexer["sameSelectedCompilerAndSysroot"]
        assert len(matching_core["physicalProjectImports"])==12
        lex="_ZN2cx3fmt6detail7lex_cppESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleE"
        indentation="_ZN2cx3fmt6detail11indentationERKNS0_5StyleEjj"
        diagnostic="_ZN2cx3fmt6detail10diagnosticESt17basic_string_viewIcSt11char_traitsIcEESsSsmm"
        named=lexer["physicalLexCppDefinition"]
        assert named[3:5]==["FUNC","GLOBAL"] and named[6]!="UND" and named[-1]==lex
        for key,symbol in (("indentation",indentation),("diagnostic",diagnostic)):
            named=matching_core["physicalCoreDefinitions"][key]
            assert named[3:5]==["FUNC","GLOBAL"] and named[6]!="UND" and named[-1]==symbol
        assert lexer["physicalProjectImports"]==[diagnostic] and consumer["physicalProjectImports"]==[lex]
        expected_provider={
            "matching-cpp-layout":"_ZN2cx3fmt6detail10layout_cppESt17basic_string_viewIcSt11char_traitsIcEENS0_8LanguageERKNS0_5StyleES5_",
            "matching-preprocessor-layout":"_ZN2cx3fmt24plan_preprocessor_layoutESt17basic_string_viewIcSt11char_traitsIcEENS0_8LanguageERKNS0_5StyleESt8optionalINS0_9ByteRangeEE",
            "matching-module-imports":"_ZN2cx3fmt6detail25format_module_import_gapsERNS1_6LayoutESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES7_",
            "matching-cpp2-layout":"_ZN2cx3fmt6detail11layout_cpp2ESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES5_",
            "matching-cpp2-contracts":"_ZN2cx3fmt6detail21layout_cpp2_contractsERNS1_6LayoutERKNS0_5StyleE",
            "matching-cpp2-imports":"_ZN2cx3fmt6detail23format_cpp2_import_gapsERNS1_6LayoutERKNS0_5StyleESt17basic_string_viewIcSt11char_traitsIcEE",
            "matching-cpp2-params":"_ZN2cx3fmt6detail25plan_cpp2_parameter_modesESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleE"}[a.unit]
        if a.unit in ("matching-cpp2-contracts","matching-cpp2-imports","matching-cpp2-params"):
            # Actual accepted same-SDK consumer now demands all three
            # exact physical symbols. Retain the original consumer, no replay.
            assert a.matching_cpp2_observation
            cpp2_receipt=a.matching_cpp2_observation.resolve(strict=True)
            cpp2=json.loads(cpp2_receipt.read_text())
            assert cpp2["scope"]=="matching-cxfmt-cpp2-layout-provider-ordinary-single-action-only"
            assert cpp2["action"]["source"]==str(source/"src/cxfmt_cpp2.cpp") and cpp2["sourceBytes"]==15775
            assert (cpp2_receipt.parent/"cxfmt_cpp2.o").stat().st_size==cpp2["objectBytes"]==170416
            assert cpp2["argv"][0]==str(driver) and f"--sysroot={sdk/'sysroot'}" in cpp2["argv"]
            assert cpp2["exitCode"]==0 and cpp2["typedSafety"]=="ordinary-native" and cpp2["typedAccepted"] and cpp2["dependencyAccepted"]
            assert cpp2["nativeCompiles"]==1 and cpp2["nativeLinks"]==0 and not cpp2["targetInvoked"]
            assert cpp2["sameSelectedCompilerAndSysroot"] and Path(cpp2["retainedMatchingCoreObservation"]).resolve(strict=True)==matching_core_receipt
            assert Path(cpp2["retainedMatchingLexerObservation"]).resolve(strict=True)==lexer_receipt
            assert Path(cpp2["retainedIncludeObservation"]).resolve(strict=True)==consumer_receipt
            named=cpp2["physicalMatchingLayoutDefinition"]
            assert len(named)==1 and named[0][3:5]==["FUNC","GLOBAL"] and named[0][6]!="UND"
            assert named[0][-1] in matching_core["physicalProjectImports"]
            assert len(cpp2["physicalProjectImports"])==6 and len(cpp2["physicalNewCpp2ProjectImports"])==3
            assert expected_provider in cpp2["physicalNewCpp2ProjectImports"] and expected_provider in cpp2["physicalProjectImports"] and expected_provider in cpp2["physicalImports"]
        else:assert expected_provider in matching_core["physicalProjectImports"] and expected_provider in matching_core["physicalImports"]
        expected_project={"matching-cpp-layout":{lex,indentation},"matching-preprocessor-layout":{lex},
            "matching-module-imports":set(),"matching-cpp2-layout":{lex,indentation},"matching-cpp2-contracts":set(),"matching-cpp2-imports":set(),"matching-cpp2-params":{lex}}[a.unit]
        if a.unit=="matching-cpp2-layout":
            # Actual known CP105 matching layout_cpp definition, not CP66.
            assert a.matching_cpp_observation
            cpp_receipt=a.matching_cpp_observation.resolve(strict=True)
            cpp=json.loads(cpp_receipt.read_text())
            assert cpp["scope"]=="matching-cxfmt-cpp-layout-provider-ordinary-single-action-only"
            assert cpp["action"]["source"]==str(source/"src/cxfmt_cpp.cpp") and cpp["sourceBytes"]==20946
            assert (cpp_receipt.parent/"cxfmt_cpp.o").stat().st_size==cpp["objectBytes"]==211984
            assert cpp["argv"][0]==str(driver) and f"--sysroot={sdk/'sysroot'}" in cpp["argv"]
            assert cpp["exitCode"]==0 and cpp["typedSafety"]=="ordinary-native" and cpp["typedAccepted"] and cpp["dependencyAccepted"]
            assert cpp["nativeCompiles"]==1 and cpp["nativeLinks"]==0 and not cpp["targetInvoked"]
            assert cpp["sameSelectedCompilerAndSysroot"] and Path(cpp["retainedMatchingCoreObservation"]).resolve(strict=True)==matching_core_receipt
            assert set(cpp["physicalProjectImports"])=={lex,indentation}
            layout_cpp="_ZN2cx3fmt6detail10layout_cppESt17basic_string_viewIcSt11char_traitsIcEENS0_8LanguageERKNS0_5StyleES5_"
            named=cpp["physicalMatchingLayoutDefinition"]
            assert len(named)==1 and named[0][3:5]==["FUNC","GLOBAL"] and named[0][6]!="UND" and named[0][-1]==layout_cpp
            expected_project.add(layout_cpp)
    if a.unit=="include-diagnostic-provider":
        # Same physical selected SDK as the accepted include-sort and
        # its matching actual lexer. Never link the earlier core object.
        assert src.stat().st_size==15174 and a.lexer_observation
        lexer_receipt=a.lexer_observation.resolve(strict=True)
        lexer=json.loads(lexer_receipt.read_text())
        assert lexer["scope"]=="matching-cxfmt-include-lexer-provider-ordinary-single-action-only"
        assert lexer["action"]["source"]==str(source/"src/cxfmt_lexer.cpp")
        assert lexer["exitCode"]==0 and lexer["typedSafety"]=="ordinary-native"
        assert lexer["nativeCompiles"]==1 and lexer["nativeLinks"]==0
        assert lexer["sameSelectedCompilerAndSysroot"] and lexer["sourceBytes"]==12114
        assert (lexer_receipt.parent/"cxfmt_lexer.o").stat().st_size==lexer["objectBytes"]==116112
        assert lexer["argv"][0]==str(driver) and f"--sysroot={sdk/'sysroot'}" in lexer["argv"]
        required_diagnostic="_ZN2cx3fmt6detail10diagnosticESt17basic_string_viewIcSt11char_traitsIcEESsSsmm"
        assert lexer["physicalProjectImports"]==[required_diagnostic] and required_diagnostic in lexer["physicalImports"]
        consumer_receipt=Path(lexer["retainedIncludeObservation"]).resolve(strict=True)
        consumer=json.loads(consumer_receipt.read_text())
        assert consumer["scope"]=="original-cxfmt-include-sort-ordinary-single-action-only" and consumer["exitCode"]==0
        assert consumer["argv"][0]==str(driver) and f"--sysroot={sdk/'sysroot'}" in consumer["argv"]
        assert (consumer_receipt.parent/"cxfmt_includes.o").stat().st_size==consumer["objectBytes"]==99040
        assert consumer["physicalProjectImports"]==[lexer["physicalLexCppDefinition"][-1]]
        old_core_receipt=Path(lexer["retainedDiagnosticSymbolObservation"]).resolve(strict=True)
        old_core=json.loads(old_core_receipt.read_text())
        assert old_core["exitCode"]==0 and old_core["sourceBytes"]==15174
        old_project={name for name in old_core["physicalImports"] if name.startswith("_ZN2cx3fmt")}
        assert len(old_project)==12
    if a.unit=="include-lexer-provider":
        # A real same-selected-SDK provider compile for the accepted
        # CP102 consumer, not replay of the different CP71 object.
        assert src.stat().st_size==12114 and a.include_observation
        consumer_receipt=a.include_observation.resolve(strict=True)
        consumer=json.loads(consumer_receipt.read_text())
        assert consumer["scope"]=="original-cxfmt-include-sort-ordinary-single-action-only"
        assert consumer["action"]["source"]==str(source/"src/cxfmt_includes.cpp")
        assert consumer["exitCode"]==0 and consumer["typedSafety"]=="ordinary-native"
        assert consumer["nativeCompiles"]==1 and consumer["nativeLinks"]==0 and consumer["sourceBytes"]==5059
        assert (consumer_receipt.parent/"cxfmt_includes.o").stat().st_size==consumer["objectBytes"]==99040
        assert consumer["argv"][0]==str(driver) and f"--sysroot={sdk/'sysroot'}" in consumer["argv"]
        required_lexer="_ZN2cx3fmt6detail7lex_cppESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleE"
        assert consumer["physicalProjectImports"]==[required_lexer] and required_lexer in consumer["physicalImports"]
        core_receipt=Path(consumer["retainedCoreObservation"]).resolve(strict=True)
        core=json.loads(core_receipt.read_text())
        assert core["scope"]=="original-cxfmt-core-ordinary-single-action-only" and core["exitCode"]==0
        named=core["physicalCoreDefinitions"]["diagnostic"]
        assert named[3:5]==["FUNC","GLOBAL"] and named[6]!="UND"
        required_diagnostic="_ZN2cx3fmt6detail10diagnosticESt17basic_string_viewIcSt11char_traitsIcEESsSsmm"
        assert named[-1]==required_diagnostic
    if a.unit in ("json-layout","cpp-contract-layout","initializer-layout","preprocessor-layout","include-sort"):
        # Real immutable CP84 accepted original core proof; no link or
        # assumption of mixed-SDK ABI compatibility.
        assert src.stat().st_size=={"json-layout":9730,"cpp-contract-layout":11780,"initializer-layout":8727,"preprocessor-layout":6416,"include-sort":5059}[a.unit] and a.core_observation
        core_receipt=a.core_observation.resolve(strict=True)
        core=json.loads(core_receipt.read_text())
        if current_selection:
            assert core["scope"]=="matching-cxfmt-include-diagnostic-provider-ordinary-single-action-only"
            assert core["argv"][0]!=str(driver) and f"--sysroot={sdk/'sysroot'}" not in core["argv"]
            assert len(core["physicalProjectImports"])==12
        else:assert core["scope"]=="original-cxfmt-core-ordinary-single-action-only"
        assert core["exitCode"]==0
        assert core["action"]["source"]==str(source/"src/cxfmt.cpp")
        assert core["typedSafety"]=="ordinary-native" and core["nativeCompiles"]==1 and core["nativeLinks"]==0
        assert (core_receipt.parent/"cxfmt.o").stat().st_size==core["objectBytes"]==190912
        expected_provider={
            "json-layout":"_ZN2cx3fmt6detail11layout_jsonESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES5_",
            "cpp-contract-layout":"_ZN2cx3fmt6detail20layout_cpp_contractsERNS1_6LayoutESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES7_",
            "initializer-layout":"_ZN2cx3fmt6detail19layout_initializersERNS1_6LayoutESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleES7_",
            "preprocessor-layout":"_ZN2cx3fmt24plan_preprocessor_layoutESt17basic_string_viewIcSt11char_traitsIcEENS0_8LanguageERKNS0_5StyleESt8optionalINS0_9ByteRangeEE",
            "include-sort":"_ZN2cx3fmt17plan_include_sortESt17basic_string_viewIcSt11char_traitsIcEESt8optionalINS0_9ByteRangeEE"}[a.unit]
        assert expected_provider in core["physicalImports"]
        if current_selection:assert expected_provider in core["physicalProjectImports"]
        expected_core={
            "_ZN2cx3fmt6detail11indentationERKNS0_5StyleEjj",
            "_ZN2cx3fmt6detail10diagnosticESt17basic_string_viewIcSt11char_traitsIcEESsSsmm"}
        assert {row[-1] for row in core["physicalCoreDefinitions"].values()}==expected_core
        expected_project=expected_core if a.unit=="json-layout" else {core["physicalCoreDefinitions"]["indentation"][-1]}
        if a.unit in ("preprocessor-layout","include-sort"):
            assert a.lexer_observation
            lexer_receipt=a.lexer_observation.resolve(strict=True)
            lexer=json.loads(lexer_receipt.read_text())
            assert lexer["scope"]=="original-cxfmt-cpp-lexer-ordinary-single-action-only" and lexer["exitCode"]==0
            assert lexer["action"]["source"]==str(source/"src/cxfmt_lexer.cpp")
            assert lexer["typedSafety"]=="ordinary-native" and lexer["nativeCompiles"]==1 and lexer["nativeLinks"]==0
            assert (lexer_receipt.parent/"cxfmt_lexer.o").stat().st_size==lexer["objectBytes"]==115136
            named=lexer["physicalLexCppDefinition"]
            assert named[3:5]==["FUNC","GLOBAL"] and named[6]!="UND"
            assert named[-1]=="_ZN2cx3fmt6detail7lex_cppESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleE"
            expected_project={named[-1]}
    manifest=tomllib.loads(manifest_path.read_text())
    assert manifest["package"]["name"]==package and manifest["package"]["cpp"]==29
    assert manifest["native"]["sources"].count(relative)==1
    observation=json.loads(a.plan_observation.read_text());inventory=observation["sourceInventory"]
    assert inventory["complete"] and inventory["kind"]=="canonical-cx-package-plan"
    assert observation["sourceRoot"]==str(source)
    assert len(inventory["actions"])==938
    actions=[row for row in inventory["actions"] if row["id"]=="tu/"+package+"/"+relative]
    assert len(actions)==1 and actions[0]["target"]==package and actions[0]["source"]==str(src) and actions[0]["present"]
    raw_plan=a.plan_observation.resolve().parent/"cx-plan.stdout"
    plan=json.loads(raw_plan.read_text())
    assert plan["target"]=="linux-x64" and plan["profile"]=="dev"
    prior=plan["packages"][package]["config"]
    assert prior["cpp"]==29 and relative in prior["native"]["sources"]
    common=manifest["native"]["common"];original_common=prior["native"]["common"]
    # The earlier completed owned-vendor include migration is the only
    # allowed root-role difference; no ambient include directories.
    assert common["includes"]==original_common["includes"]+original_common["systemIncludes"]
    assert common["defines"]==original_common["defines"] and common["flags"]==original_common["flags"]
    assert "system-includes" not in common
    assert manifest["native"]["target"]["linux-x64"]==prior["native"]["target"]["linux-x64"]=={"link":["-lcrypto"]}
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    obj=out/(stem+".o");diag=out/"unit.diagnostic.json"
    typed=out/"unit.typed.json";dep=out/"unit.dependencies.json";trace=out/"unit.trace"
    argv=[driver,"--backend=native","--compile-device=cpu","--target=linux",
          "-std=c++29","-nostdinc","-nostdinc++",f"--sysroot={sdk/'sysroot'}",
          "-O0","-fdiagnostics-color=never","-ffreestanding","--sdk-component=freestanding-runtime"]
    for item in common["includes"]:argv+=["-I",source/item]
    argv+=common["flags"]
    for item in common["defines"]:argv+=["-D",item]
    argv += [f"--diagnostic-facts={diag}",f"--typed-facts={typed}",f"--dependency-facts={dep}","-c",src,"-o",obj]
    tracer=Path(shutil.which(a.strace) or a.strace).resolve(strict=True)
    env={**os.environ,"LC_ALL":"C","NO_COLOR":"1","PATH":str(driver.parent)}
    for key in ("CX_CXX","CX_SCANNER","GCC_EXEC_PREFIX","COMPILER_PATH","CPATH","C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH","DEPENDENCIES_OUTPUT","LD_LIBRARY_PATH"):
        env.pop(key,None)
    t=time.monotonic_ns()
    proc=subprocess.run([str(tracer),"-f","-qq","-e","trace=execve,execveat,connect","-s","8192","-o",str(trace),*map(str,argv)],
        cwd=source,env=env,capture_output=True,timeout=120)
    elapsed=time.monotonic_ns()-t
    (out/"unit.stdout").write_bytes(proc.stdout);(out/"unit.stderr").write_bytes(proc.stderr)
    raw=trace.read_text();executed=re.findall(r'execve\("([^"]+)"',raw)
    detail={"schema":"cx-native-required-tu-frontier/1","scope":{"module-imports":"original-cxfmt-module-imports-ordinary-single-action-only","cpp-layout":"original-cxfmt-cpp-layout-ordinary-single-action-only","cpp-lexer":"original-cxfmt-cpp-lexer-ordinary-single-action-only","fmt-core":"original-cxfmt-core-ordinary-single-action-only","json-layout":"original-cxfmt-json-layout-ordinary-single-action-only","cpp-contract-layout":"original-cxfmt-cpp-contract-layout-ordinary-single-action-only","initializer-layout":"original-cxfmt-initializer-layout-ordinary-single-action-only","preprocessor-layout":"original-cxfmt-preprocessor-layout-ordinary-single-action-only","include-sort":"original-cxfmt-include-sort-ordinary-single-action-only","include-lexer-provider":"matching-cxfmt-include-lexer-provider-ordinary-single-action-only","include-diagnostic-provider":"matching-cxfmt-include-diagnostic-provider-ordinary-single-action-only","matching-cpp-layout":"matching-cxfmt-cpp-layout-provider-ordinary-single-action-only","matching-preprocessor-layout":"matching-cxfmt-preprocessor-layout-provider-ordinary-single-action-only","matching-module-imports":"matching-cxfmt-module-imports-provider-ordinary-single-action-only","matching-cpp2-layout":"matching-cxfmt-cpp2-layout-provider-ordinary-single-action-only","matching-cpp2-contracts":"matching-cxfmt-cpp2-contracts-provider-ordinary-single-action-only","matching-cpp2-imports":"matching-cxfmt-cpp2-imports-provider-ordinary-single-action-only","matching-cpp2-params":"matching-cxfmt-cpp2-params-provider-ordinary-single-action-only",
        "markdown-layout":"current-selected-cxfmt-markdown-layout-ordinary-single-action-only",
        "cpp29-requires-layout":"current-selected-cxfmt-cpp29-requires-layout-ordinary-single-action-only",
        "capnp-layout":"current-selected-cxfmt-capnp-layout-ordinary-single-action-only",
        "toml-layout":"current-selected-cxfmt-toml-layout-ordinary-single-action-only",
        "current-module-imports":"current-selected-cxfmt-module-imports-ordinary-single-action-only",
        "current-include-sort":"current-selected-cxfmt-include-sort-ordinary-single-action-only",
        "current-preprocessor-layout":"current-selected-cxfmt-preprocessor-layout-ordinary-single-action-only",
        "current-cpp-layout":"current-selected-cxfmt-cpp-layout-ordinary-single-action-only",
        "current-cpp2-layout":"current-selected-cxfmt-cpp2-layout-ordinary-single-action-only",
        "current-lexer":"current-selected-cxfmt-lexer-ordinary-single-action-only",
        "current-cpp2-contracts":"current-selected-cxfmt-cpp2-contracts-ordinary-single-action-only",
        "current-cpp2-imports":"current-selected-cxfmt-cpp2-imports-ordinary-single-action-only",
        "current-cpp2-params":"current-selected-cxfmt-cpp2-params-ordinary-single-action-only"}[a.unit],
        "action":actions[0],"sourceBytes":src.stat().st_size,"manifest":str(manifest_path),"canonicalPlan":str(raw_plan),
        "manifestCommon":common,"originalPlanCommon":original_common,"planProfile":plan["profile"],
        "planObservation":str(a.plan_observation.resolve()),"requires":manifest.get("requires",{}),
        "argv":list(map(str,argv)),"exitCode":proc.returncode,"elapsedNs":elapsed,"executed":executed,
        "objectExists":obj.exists(),"nativeCompileRequests":1,"nativeCompiles":int(diag.is_file() or obj.exists()),
        "nativeLinks":0,"targetInvoked":False,"strict":False,"fullProductAccepted":False}
    if current_selection:
        detail["scope"]="current-selected-cxfmt-"+(a.unit.removeprefix("current-") if current_direct or current_transitive else a.unit)+"-ordinary-single-action-only"
        detail["currentSdkReceipt"]=str(current_receipt)
        detail["currentSdkMetadata"]=str(sdk_metadata)
        if current_core:
            detail["historicalCoreObservation"]=str(core_receipt)
            detail["sameSelectedCompilerAndSysrootAsHistoricalCore"]=False
            detail["currentConsumerObservations"]=[str(path) for path,_ in current_consumers.values()]
            detail["currentConsumerDemand"]=sorted(demanded)
        elif additional:
            detail["currentCoreObservation"]=str(current_core_receipt)
            if current_transitive:
                detail["currentTransitiveDemand"]=expected_provider
                detail["currentTransitiveDemandObservations"]=[str(transitive_consumers[k]) for k in consumer_roles[a.unit]]
            else:detail["currentCoreDemand"]=expected_provider
        else:
            detail["historicalCoreObservation"]=str(core_receipt)
            detail["sameSelectedCompilerAndSysrootAsHistoricalCore"]=False
            detail["historicalDemand"]=expected_provider
            detail["historicalProjectImports"]=sorted(expected_project)
        detail["historicalObjectNotLinked"]=True
    elif a.unit in ("json-layout","cpp-contract-layout","initializer-layout","preprocessor-layout","include-sort"):
        detail["retainedCoreObservation"]=str(core_receipt)
    if a.unit in ("preprocessor-layout","include-sort"):detail["retainedLexerObservation"]=str(lexer_receipt)
    if a.unit=="include-lexer-provider":
        detail["retainedIncludeObservation"]=str(consumer_receipt)
        detail["sameSelectedCompilerAndSysroot"]=True
        detail["retainedDiagnosticSymbolObservation"]=str(core_receipt)
    if a.unit=="include-diagnostic-provider":
        detail["retainedMatchingLexerObservation"]=str(lexer_receipt)
        detail["retainedIncludeObservation"]=str(consumer_receipt)
        detail["sameSelectedCompilerAndSysroot"]=True
        detail["retainedOriginalCoreSymbolObservation"]=str(old_core_receipt)
    if a.unit in ("matching-cpp-layout","matching-preprocessor-layout","matching-module-imports","matching-cpp2-layout","matching-cpp2-contracts","matching-cpp2-imports","matching-cpp2-params"):
        detail["retainedMatchingCoreObservation"]=str(matching_core_receipt)
        detail["retainedMatchingLexerObservation"]=str(lexer_receipt)
        detail["retainedIncludeObservation"]=str(consumer_receipt)
        detail["sameSelectedCompilerAndSysroot"]=True
        if a.unit=="matching-cpp2-layout":detail["retainedMatchingCppObservation"]=str(cpp_receipt)
        if a.unit in ("matching-cpp2-contracts","matching-cpp2-imports","matching-cpp2-params"):detail["retainedMatchingCpp2Observation"]=str(cpp2_receipt)
    if diag.is_file():detail["diagnostics"]=json.loads(diag.read_text())
    if typed.is_file():detail["typedAccepted"]=json.loads(typed.read_text()).get("accepted")
    if dep.is_file():detail["dependencyAccepted"]=json.loads(dep.read_text()).get("accepted")
    def save():(out/"observation.json").write_text(json.dumps(detail,indent=2)+"\n")
    save()
    assert executed==[str(driver)] and "execveat(" not in raw and "connect(" not in raw
    if proc.returncode!=0:
        assert proc.returncode in (1,2) and not obj.exists(),detail
        if diag.is_file():assert detail["diagnostics"]["accepted"] is False
        else:assert proc.returncode==2 and proc.stderr.strip(),detail
        assert detail.get("typedAccepted") is not True and detail.get("dependencyAccepted") is not True
    else:
        assert obj.is_file() and obj.read_bytes().startswith(bytes([127])+b"ELF")
        d=json.loads(dep.read_text());t=json.loads(typed.read_text())
        assert d["accepted"] and d["complete"] and d["objectBytes"]==obj.stat().st_size
        assert t["accepted"] and t["safety"]=="ordinary-native"
        inputs={Path(x["path"]).resolve() for x in d["inputs"]}
        # Check exact real source and local dependency chain, not an isolated
        # substitute. Standard wrappers come from the actual selected SDK.
        own={src.resolve(),(source/"src/cxfmt_internal.hpp").resolve(),(source/"src/cxfmt.hpp").resolve()}
        if a.unit=="module-imports":own.add((source/"src/cxfmt_module_imports.hpp").resolve())
        if a.unit=="json-layout":own.add((source/"src/cxfmt_json_layout.hpp").resolve())
        if a.unit=="cpp-contract-layout":own.add((source/"src/cxfmt_cpp_contract_layout.hpp").resolve())
        if a.unit=="initializer-layout":own.add((source/"src/cxfmt_initializer_layout.hpp").resolve())
        if a.unit=="preprocessor-layout":own.add((source/"src/cxfmt_preprocessor_layout.hpp").resolve())
        if a.unit=="include-sort":own.add((source/"src/cxfmt_includes.hpp").resolve())
        if a.unit=="include-lexer-provider":own.add((source/"src/cxfmt_owned_view.hpp").resolve())
        if a.unit=="include-diagnostic-provider":own.add((source/"src/cxfmt_owned_view.hpp").resolve())
        if a.unit in ("matching-cpp-layout","matching-preprocessor-layout","matching-module-imports"):
            own.add((source/"src/cxfmt_owned_view.hpp").resolve())
        if a.unit=="matching-module-imports":own.add((source/"src/cxfmt_module_imports.hpp").resolve())
        if a.unit=="matching-cpp2-layout":
            own.add((source/"src/cxfmt_owned_view.hpp").resolve())
            own.add((sdk/"sysroot/usr/lib/cxc/freestanding-headers/include/utility").resolve())
            own.update((source/"src"/n).resolve() for n in ("cxfmt_cpp2.hpp","cxfmt_cpp2_parameter_modes.hpp","cxfmt_cpp2_import_layout.hpp","cxfmt_cpp2_contract_layout.hpp"))
        if a.unit=="matching-cpp-layout":own.add((source/"src/cxfmt_joined_operator.hpp").resolve())
        if a.unit=="matching-preprocessor-layout":own.add((source/"src/cxfmt_preprocessor_layout.hpp").resolve())
        if a.unit in ("matching-cpp2-contracts","matching-cpp2-imports","matching-cpp2-params"):
            own.add((source/"src"/(stem+".hpp")).resolve())
        if a.unit in ("matching-cpp2-contracts","matching-cpp2-imports","matching-cpp2-params"):own.add((source/"src/cxfmt_owned_view.hpp").resolve())
        if current_selection:
            if not additional:own.add((source/"src/cxfmt_owned_view.hpp").resolve())
            elif a.unit=="markdown-layout":
                own.discard((source/"src/cxfmt_internal.hpp").resolve())
                own.add((source/"src/cxfmt_markdown.hpp").resolve())
            elif a.unit=="cpp29-requires-layout":
                own.add((source/"src/cxfmt_cpp29_requires_groups.hpp").resolve())
            if current_direct:
                own.add((source/"src/cxfmt_owned_view.hpp").resolve())
                direct_headers={'current-module-imports': ('cxfmt_module_imports.hpp',), 'current-include-sort': ('cxfmt_includes.hpp', 'cxfmt_include_order.hpp'), 'current-preprocessor-layout': ('cxfmt_preprocessor_layout.hpp',), 'current-cpp-layout': ('cxfmt_joined_operator.hpp',), 'current-cpp2-layout': ('cxfmt_cpp2.hpp', 'cxfmt_cpp2_parameter_modes.hpp', 'cxfmt_cpp2_import_layout.hpp', 'cxfmt_cpp2_contract_layout.hpp')}
                own.update((source/"src"/name).resolve() for name in direct_headers[a.unit])
                own.add((sdk/"sysroot/usr/lib/cxc/freestanding-headers/include/utility").resolve())
            if current_transitive:
                own.add((source/"src/cxfmt_owned_view.hpp").resolve())
                transitive_headers={'current-lexer': (), 'current-cpp2-contracts': ('cxfmt_cpp2_contract_layout.hpp',), 'current-cpp2-imports': ('cxfmt_cpp2_import_layout.hpp',), 'current-cpp2-params': ('cxfmt_cpp2_parameter_modes.hpp',)}
                own.update((source/"src"/name).resolve() for name in transitive_headers[a.unit])
                if a.unit=="current-lexer":own.add((sdk/"sysroot/usr/lib/cxc/freestanding-headers/include/utility").resolve())
            if a.unit in ("markdown-layout","cpp29-requires-layout","capnp-layout"):
                own.add((source/"src/cxfmt_ascii.hpp").resolve())
                own.add((source/"src/cxfmt_owned_view.hpp").resolve())
            if a.unit in ("capnp-layout","markdown-layout"):
                own.add((sdk/"sysroot/usr/lib/cxc/freestanding-headers/include/utility").resolve())
            assert all(x.is_relative_to(source) or x.is_relative_to(sdk/"sysroot") for x in inputs),inputs
        assert own<=inputs
        detail.update(objectBytes=obj.stat().st_size,dependencyInputs=len(d["inputs"]),typedSafety=t["safety"])
        save()
        if a.unit in ("cpp-layout","cpp-lexer","fmt-core","json-layout","cpp-contract-layout","initializer-layout","preprocessor-layout","include-sort","include-lexer-provider","include-diagnostic-provider","matching-cpp-layout","matching-preprocessor-layout","matching-module-imports","matching-cpp2-layout","matching-cpp2-contracts","matching-cpp2-imports","matching-cpp2-params") or additional:
            # A read-only physical inventory after acceptance; not another compiler action.
            physical=subprocess.run(["readelf","-W","-s","-r",str(obj)],capture_output=True,timeout=30)
            (out/"unit.readelf").write_bytes(physical.stdout);(out/"unit.readelf.stderr").write_bytes(physical.stderr)
            assert physical.returncode==0
            imports=[line.split()[-1] for line in physical.stdout.decode().splitlines() if len(line.split())>=8 and line.split()[6]=="UND"]
            detail["physicalImports"]=sorted(set(imports));save()
            if a.unit in ("cpp-lexer","include-lexer-provider"):
                # Exact real lex_cpp definition demanded by the retained
                # CP66 original layout physical import, not a mock provider.
                symbol="_ZN2cx3fmt6detail7lex_cppESt17basic_string_viewIcSt11char_traitsIcEERKNS0_5StyleE"
                rows=[line.split() for line in physical.stdout.decode().splitlines()]
                definitions=[row for row in rows if len(row)>=8 and row[-1]==symbol and row[3]=="FUNC" and row[4]=="GLOBAL" and row[6]!="UND"]
                assert len(definitions)==1 and symbol not in detail["physicalImports"],definitions
                detail["physicalLexCppDefinition"]=definitions[0];save()
                if a.unit=="include-lexer-provider":
                    assert symbol==required_lexer
                    actual_project={name for name in detail["physicalImports"] if name.startswith("_ZN2cx3fmt")}
                    detail["physicalProjectImports"]=sorted(actual_project);save()
                    assert actual_project=={required_diagnostic},actual_project
            if a.unit in ("fmt-core","include-diagnostic-provider"):
                # Exact actual imports from retained CP66 layout and CP71
                # lexer. The genuine original owner must export both.
                required={
                    "indentation":"_ZN2cx3fmt6detail11indentationERKNS0_5StyleEjj",
                    "diagnostic":"_ZN2cx3fmt6detail10diagnosticESt17basic_string_viewIcSt11char_traitsIcEESsSsmm"}
                rows=[line.split() for line in physical.stdout.decode().splitlines()]
                definitions={}
                for name,symbol in required.items():
                    matches=[row for row in rows if len(row)>=8 and row[-1]==symbol and row[3]=="FUNC" and row[4]=="GLOBAL" and row[6]!="UND"]
                    assert len(matches)==1 and symbol not in detail["physicalImports"],(name,matches)
                    definitions[name]=matches[0]
                detail["physicalCoreDefinitions"]=definitions;save()
                if current_core:
                    assert {x[-1] for x in definitions.values()}==demanded
                    actual_project={name for name in detail["physicalImports"] if name.startswith("_ZN2cx3fmt")}
                    detail["physicalProjectImports"]=sorted(actual_project)
                    detail["historicalProjectImportsMatch"]=actual_project==set(historical["physicalProjectImports"]);save()
                if a.unit=="include-diagnostic-provider":
                    assert definitions["diagnostic"][-1]==required_diagnostic
                    actual_project={name for name in detail["physicalImports"] if name.startswith("_ZN2cx3fmt")}
                    detail["physicalProjectImports"]=sorted(actual_project);save()
                    assert actual_project==old_project,(actual_project,old_project)
            if a.unit in ("matching-cpp-layout","matching-preprocessor-layout","matching-module-imports","matching-cpp2-layout","matching-cpp2-contracts","matching-cpp2-imports","matching-cpp2-params"):
                rows=[line.split() for line in physical.stdout.decode().splitlines()]
                matches=[row for row in rows if len(row)>=8 and row[-1]==expected_provider and row[3]=="FUNC" and row[4]=="GLOBAL" and row[6]!="UND"]
                actual_project={symbol for symbol in detail["physicalImports"] if symbol.startswith("_ZN2cx3fmt")}
                detail["physicalMatchingLayoutDefinition"]=matches
                detail["physicalProjectImports"]=sorted(actual_project);save()
                assert len(matches)==1 and expected_provider not in detail["physicalImports"],matches
                if a.unit=="matching-cpp2-layout":
                    # These are the three actual source-level named calls,
                    # not asserted old physical exports. Preserve exact
                    # observed mangled names before comparing role prefixes.
                    unresolved=actual_project-expected_project
                    detail["physicalNewCpp2ProjectImports"]=sorted(unresolved);save()
                    roles=("plan_cpp2_parameter_modes","format_cpp2_import_gaps","layout_cpp2_contracts")
                    prefixes={"_ZN2cx3fmt6detail"+str(len(role))+role for role in roles}
                    assert expected_project<=actual_project,(actual_project,expected_project)
                    assert len(unresolved)==3 and all(sum(name.startswith(prefix) for name in unresolved)==1 for prefix in prefixes),unresolved
                else:assert actual_project==expected_project,(actual_project,expected_project)
            if a.unit in ("json-layout","cpp-contract-layout","initializer-layout","preprocessor-layout","include-sort"):
                rows=[line.split() for line in physical.stdout.decode().splitlines()]
                matches=[row for row in rows if len(row)>=8 and row[-1]==expected_provider and row[3]=="FUNC" and row[4]=="GLOBAL" and row[6]!="UND"]
                actual_project={symbol for symbol in detail["physicalImports"] if symbol.startswith("_ZN2cx3fmt")}
                key={"json-layout":"physicalJsonLayoutDefinitions","cpp-contract-layout":"physicalCppContractDefinitions","initializer-layout":"physicalInitializerDefinitions","preprocessor-layout":"physicalPreprocessorDefinitions","include-sort":"physicalIncludeSortDefinitions"}[a.unit]
                detail[key]=matches
                detail["physicalProjectImports"]=sorted(actual_project);save()
                assert len(matches)==1 and expected_provider not in detail["physicalImports"],matches
                if current_selection:
                    # Current physical imports are measured, not guessed or
                    # classified as compatible with the historical SDK.
                    detail["historicalProjectImportsMatch"]=actual_project==expected_project;save()
                else:assert actual_project==expected_project,(actual_project,expected_project)
            if additional:
                rows=[line.split() for line in physical.stdout.decode().splitlines()]
                matches=[row for row in rows if len(row)>=8 and row[-1]==expected_provider and row[3]=="FUNC" and row[4]=="GLOBAL" and row[6]!="UND"]
                actual_project={symbol for symbol in detail["physicalImports"] if symbol.startswith("_ZN2cx3fmt")}
                detail["physicalCurrentProviderDefinition"]=matches
                detail["physicalProjectImports"]=sorted(actual_project);save()
                assert len(matches)==1 and expected_provider not in detail["physicalImports"],matches
    print(json.dumps(detail))
if __name__=="__main__":main()
