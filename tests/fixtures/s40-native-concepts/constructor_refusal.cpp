#include <concepts>
struct Deleted{Deleted()=delete;};
template<class T> requires std::constructible_from<T>
int only(){return 42;}
int main(){return only<Deleted>();}
