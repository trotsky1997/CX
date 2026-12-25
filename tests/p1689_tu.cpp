// SPDX-License-Identifier: Apache-2.0
#include "../src/p1689_tu.hpp"
#include <cassert>
#include <iostream>
int main(int argc,char** argv) {
 using J=nlohmann::json;
 J rule={{"primary-output","x.o"},{"provides",J::array({{{"logical-name","M"}}})}};
 J doc={{"version",1},{"rules",J::array({rule})}};
 assert(cx::p1689_tu(doc,"x.o",false)->interface);
 assert(!cx::p1689_tu(doc,"other.o",false));
 doc["rules"].push_back(rule);assert(!cx::p1689_tu(doc,"x.o",false));
 assert(!cx::cxc_batch_capability({{"moduleCompilation",{{"batchCompile",true}}}}));
 const J cap={{"moduleCompilation",{{"batchCompile",true},{"objectLayout","per-unit"},{"batchOrder","dependency-first"}}}};
 assert(cx::cxc_batch_capability(cap));
 if(argc==2&&std::string(argv[1])=="--capabilities") {
    J x;std::cin>>x;return cx::cxc_batch_capability(x)?0:1;
 }
 if(argc<2)return 0;
 J x;std::cin>>x;auto got=cx::p1689_tu(x,argv[1],false);if(!got)return 2;
 std::cout<<J{{"module",got->module},{"interface",got->interface},{"imports",got->imports}}<<'\n';
}
