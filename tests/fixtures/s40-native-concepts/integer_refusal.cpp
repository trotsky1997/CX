#include "integer_concept.hpp"
template<cx::integer T> int only(T){return 42;}
int main(){return only(true);}
