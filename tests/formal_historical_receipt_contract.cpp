// SPDX-License-Identifier: Apache-2.0
#include "formal_historical_receipt.hpp"
using namespace cx::formal;
int main(int argc,char** argv){
    if(argc<8)return 1;
    HistoricalReceipt actual,relocated,different,checked,semantic,flags;
    Text why;
    if(!read_historical_receipt(Text(argv[1]),actual,why)||!actual.valid()||
       actual.schema!="cx.formal.task.v1"||actual.operation!="observe"||
       actual.status!="pending"||actual.exit_code!=3||actual.scoped_recorded||
       actual.proof_status!="observed"||!actual.graph_identity.empty())return 2;
    if(!read_historical_receipt(Text(argv[2]),relocated,why)||!relocated.valid()||
       relocated.path==actual.path||relocated.directory!=actual.directory||
       !comparable_historical_receipts(actual,relocated,why))return 3;
    if(!read_historical_receipt(Text(argv[3]),different,why)||
       comparable_historical_receipts(actual,different,why)||why!="recorded source identity or order differs")return 4;
    if(!read_historical_receipt(Text(argv[4]),checked,why)||checked.operation!="strict"||
       checked.status!="verified-scoped"||!checked.scoped_recorded||checked.exit_code!=0||
       checked.scope!="native-runtime-scope-v1")return 5;
    if(!read_historical_receipt(Text(argv[5]),semantic,why)||semantic.status!="refused"||
       !semantic.scope.empty()||semantic.scoped_recorded)return 6;
    if(!read_historical_receipt(Text(argv[6]),flags,why)||
       comparable_historical_receipts(actual,flags,why)||why!="recorded compiler flags differ")return 7;
    for(int i=7;i<argc;++i){
        HistoricalReceipt rejected;
        if(read_historical_receipt(Text(argv[i]),rejected,why)||rejected.valid()||
           rejected.root()!=cx::formal_json::missing||why.empty())return 8;
    }
    return 42;
}
