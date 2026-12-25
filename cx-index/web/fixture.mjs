// Synthetic UI fixture. No database, ingestion, or external source read.
export const catalog = {
  snapshotId: "fixture-local-01", observedAt: "2026-12-25T00:00:00Z", coverage: "partial",
  providers: [{id:"cx",label:"CX",coverage:"fixture"},{id:"vcpkg",label:"vcpkg",coverage:"partial"},{id:"conan",label:"Conan",coverage:"partial"},{id:"bcr",label:"Bazel Central Registry",coverage:"unknown"}],
  packages: [
    {id:"fixture-cx-native-cx-core",provider:"cx",registry:"native",name:"cx-core",version:"0.1.0",revision:null,description:"Core C++ library interfaces and runtime primitives.",license:"Apache-2.0",capability:"native",targets:["linux-x64","windows-x64"],status:"observed",observedAt:"2026-12-24"},
    {id:"fixture-vcpkg-default-fmt",provider:"vcpkg",registry:"default",name:"fmt",version:"11.2.0",revision:"1",description:"A formatting library for C++.",license:"MIT",capability:"metadata-only",targets:["linux-x64"],status:"observed",observedAt:"2026-12-23"},
    {id:"fixture-conan-center-fmt",provider:"conan",registry:"center",name:"fmt",version:"11.2.0",revision:"fixture-recipe",description:"Independent Conan metadata observation for fmt.",license:null,capability:"metadata-only",targets:[],status:"observed",observedAt:"2026-12-22"},
    {id:"fixture-bcr-central-abseil",provider:"bcr",registry:"central",name:"abseil-cpp",version:"20250127.0",revision:null,description:"Illustrative Bazel module metadata.",license:"Apache-2.0",capability:"unknown",targets:[],status:"observed",observedAt:"2026-12-21"},
    {id:"fixture-cx-native-old-demo",provider:"cx",registry:"native",name:"old-demo",version:"0.1.0",revision:null,description:"Illustrative historical package entry.",license:null,capability:"withdrawn",targets:[],status:"withdrawn",observedAt:"2026-12-20"}
  ]
};
export const capabilityNames = {native:"CX native","metadata-only":"Metadata only",unknown:"Unknown",withdrawn:"Withdrawn"};

// Synthetic per-package details. Missing means not observed, not empty.
export const packageDetails = {
  "fixture-cx-native-cx-core": {
    readme:["Core C++ library interfaces and runtime primitives.","This is illustrative package documentation; no upstream README has been fetched."],
    features:[{name:"core",description:"Illustrative core interface"}],
    versions:[{version:"0.1.0",revision:null,status:"observed"},{version:"0.0.1",revision:null,status:"withdrawn"}],
    variants:[{target:"linux-x64",abi:"unknown",status:"observed"},{target:"windows-x64",abi:"unknown",status:"observed"}],dependencies:[]
  },
  "fixture-vcpkg-default-fmt": {
    readme:["Illustrative formatting library metadata."],features:null,
    versions:[{version:"11.2.0",revision:"1",status:"observed"}],
    variants:[{target:"linux-x64",abi:"unknown",status:"observed"}],
    dependencies:[{name:"example-build-helper",role:"build",constraint:"unknown",condition:"fixture-only",resolution:"unresolved"}]
  },
  "fixture-conan-center-fmt": {readme:null,features:null,versions:[{version:"11.2.0",revision:"fixture-recipe",status:"observed"}],variants:null,dependencies:null}
};
