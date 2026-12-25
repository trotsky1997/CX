// Independent synthetic graph fixture, not a claim about upstream packages.
// Explicit target IDs are test relationships only, never resolver output.
export const relationshipFixture={
 snapshotId:"fixture-local-01",coverage:"partial",scope:"synthetic-relationship-test",
 records:[
  {id:"fixture-cx-native-cx-core",label:"cx/native/cx-core@0.1.0",sourceId:"fixture-rel-source-cx",checkpoint:"test-r1"},
  {id:"fixture-vcpkg-default-fmt",label:"vcpkg/default/fmt@11.2.0#1",sourceId:"fixture-rel-source-vcpkg",checkpoint:"test-r2"},
  {id:"fixture-conan-center-fmt",label:"conan/center/fmt@11.2.0#fixture-recipe",sourceId:"fixture-rel-source-conan",checkpoint:null},
  {id:"fixture-dependency-demo",label:"fixture/local/demo@1.0",sourceId:"fixture-rel-source-demo",checkpoint:"test-r1"}
 ],
 observations:[
  {id:"edge-demo-core",owner:"fixture-dependency-demo",target:"fixture-cx-native-cx-core",name:"cx-core",role:"runtime",condition:"feature=demo",unresolved:false,sourceId:"fixture-rel-source-demo"},
  {id:"edge-core-fmt",owner:"fixture-cx-native-cx-core",target:"fixture-vcpkg-default-fmt",name:"fmt",role:"build",condition:"target=linux-x64",unresolved:false,sourceId:"fixture-rel-source-cx"},
  {id:"edge-core-other",owner:"fixture-cx-native-cx-core",target:null,name:"other-library",role:null,condition:null,unresolved:null,sourceId:"fixture-rel-source-cx"},
  {id:"edge-fmt-helper",owner:"fixture-vcpkg-default-fmt",target:null,name:"example-build-helper",role:"build",condition:"fixture-only",unresolved:true,sourceId:"fixture-rel-source-vcpkg"},
  {id:"edge-conan-core",owner:"fixture-conan-center-fmt",target:"fixture-cx-native-cx-core",name:"cx-core",role:"test",condition:"fixture-only",unresolved:false,sourceId:"fixture-rel-source-conan"}
 ]
};
