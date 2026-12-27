// SPDX-License-Identifier: Apache-2.0
#include "formal_historical_receipt.hpp"
using namespace cx::formal;
namespace {
bool fresh(const HistoricalReceipt& receipt,Text& why){
    const auto& d=receipt.doc();
    return validate_formal_proof(d,d.field(receipt.root(),View("formalProof")),why,nullptr,true);
}
bool state(const HistoricalReceipt& receipt,const char* top,const char* sixth){
    const auto& d=receipt.doc();const auto p=d.field(receipt.root(),View("formalProof"));
    const auto os=d.field(p,View("obligations"));
    return d.text_is(d.field(p,View("status")),View(top))&&
        d.text_is(d.field(d.child(os,5),View("state")),View(sixth));
}
}
int main(int argc,char** argv){
    if(argc<5)return 1;
    HistoricalReceipt old,observed,not_applicable;Text why;
    if(!read_historical_receipt(Text(argv[1]),old,why)||!state(old,"observed","pending")||
       fresh(old,why)||why!="unsupported ruleGraph revision")return 2;
    if(!read_historical_receipt(Text(argv[2]),observed,why)||!fresh(observed,why)||!state(observed,"observed","observed"))return 3;
    if(!read_historical_receipt(Text(argv[3]),not_applicable,why)||!fresh(not_applicable,why)||!state(not_applicable,"not-applicable","not-run"))return 4;
    if(old.graph_identity.empty()||observed.graph_identity.empty()||old.graph_identity==observed.graph_identity||
       observed.graph_identity!=not_applicable.graph_identity||
       comparable_historical_receipts(old,observed,why))return 6;
    for(int i=4;i<argc;++i){
        HistoricalReceipt bad;
        if(read_historical_receipt(Text(argv[i]),bad,why)||bad.valid()||why.empty())return 7;
    }
    return 42;
}
