#include <cx/test/native_test.hpp>
extern "C" int observed_answer() noexcept;
static void actual_case(cx::test::NativeTestCase& test) noexcept {
    cx::ByteBuffer message;
    (void)message.try_append(118u);
    (void)test.expect(observed_answer()==42,message);
}
int main() {
    cx::test::NativeTestRegistry registry;
    cx::ByteBuffer name;
    if(!name.try_append(99u))return 11;
    if(registry.register_case(1,name,actual_case)!=cx::test::NativeTestStatus::ok)return 12;
    cx::test::NativeTestSummary summary;
    if(registry.run(summary)!=cx::test::NativeTestStatus::ok)return 13;
    if(summary.registered!=1u||summary.executed!=1u||summary.assertions!=1u||
       summary.limited_cases||summary.empty_cases||summary.invalid_diagnostic_cases)return 14;
    cx::test::NativeTestResult result;
    if(!registry.try_result(0,result)||result.id!=1||result.assertions!=1u||!result.diagnostic_valid)return 15;
    if(summary.all_passed()) {
        if(summary.passed!=1u||summary.failed!=0u||summary.failures!=0u||
           result.state!=cx::test::NativeTestState::passed||result.failures!=0u)return 16;
        return 0;
    }
    unsigned diagnostic=0;
    if(summary.passed!=0u||summary.failed!=1u||summary.failures!=1u||
       result.state!=cx::test::NativeTestState::failed||result.failures!=1u||
       result.first_diagnostic.size()!=1||!result.first_diagnostic.try_read(0,diagnostic)||diagnostic!=118u)return 17;
    return 7;
}
