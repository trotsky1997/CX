// SPDX-License-Identifier: Apache-2.0
#include <cx/test/native_test_report.hpp>
using namespace cx;
using namespace cx::test;
ByteBuffer name(const char* value){ByteBuffer b;for(int i=0;value[i]!=0;++i)(void)b.try_append(static_cast<unsigned char>(value[i]));return b;}
void pass(NativeTestCase& item) noexcept{(void)item.expect(true);}
int main(){
    NativeTestRegistry registry;
    NativeTestSummary summary;
    NativeTestReportBuffer output;NativeTestReportResult report;
    if(!output.try_append(42u)||serialize_test_report(registry,summary,output,report)!=NativeTestReportStatus::invalid_suite||output.size()!=1)return 1;
    if(registry.register_case(9,name("pass"),pass)!=NativeTestStatus::ok||
       registry.run(summary)!=NativeTestStatus::ok||!summary.all_passed())return 2;
    if(serialize_test_report(registry,summary,output,report)!=NativeTestReportStatus::ok||
       report.case_records!=1u||report.diagnostic_records!=0u||report.summary_records!=1u||
       report.model_nodes!=20u||report.committed_bytes!=static_cast<unsigned>(output.size())||
       report.json_bytes+2u!=report.committed_bytes)return 3;
    NativeTestReportBuffer saved;if(!saved.try_replace(output))return 4;
    NativeTestSummary mismatch=summary;mismatch.passed=0;
    if(serialize_test_report(registry,mismatch,output,report)!=NativeTestReportStatus::invalid_suite||
       report.committed_bytes!=0u||output.size()!=saved.size())return 5;
    if(serialize_test_report(registry,summary,output,report,-1)!=NativeTestReportStatus::invalid_options||
       report.committed_bytes!=0u||output.size()!=saved.size())return 6;
    unsigned int a=0,b=0;
    for(int i=0;i<output.size();++i)if(!output.try_read(i,a)||!saved.try_read(i,b)||a!=b)return 7;
    NativeTestReportBuffer tiny;
    if(!tiny.try_set_capacity(1)||!tiny.try_append(42u)||
       serialize_test_report(registry,summary,tiny,report)!=NativeTestReportStatus::capacity||
       report.committed_bytes!=0u||tiny.size()!=1||!tiny.try_read(0,a)||a!=42u)return 8;
    NativeTestRegistry empty;NativeTestSummary zero;
    if(empty.run(zero)!=NativeTestStatus::ok||zero.all_passed()||
       serialize_test_report(empty,zero,output,report)!=NativeTestReportStatus::ok||
       report.case_records!=0u||report.diagnostic_records!=0u||report.summary_records!=1u||report.model_nodes!=11u)return 9;
    return 42;
}
