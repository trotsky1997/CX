import cx.core;
extern "C" int core_header_value() noexcept;
int main() {
    if(!cx_core_byte_in_range(255u)||cx_core_byte_in_range(256u))return 1;
    if(!cx_core_capacity_in_range(64)||cx_core_capacity_in_range(65))return 2;
    int answer=core_header_value();
    if(answer!=42)return 3;
    return answer;
}
