// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
#include <iterator>
#include <vector>
#include <map>

struct Base {};
struct Derived : Base {};
struct Far : Derived {};
struct Else {};
class Private : private Base {};
struct Left : Base {};
struct Right : Base {};
struct Ambiguous : Left, Right {};
union Union { int member; };
struct Incomplete;

using std::is_base_of;
static_assert(is_base_of<Base,Base>::value);
static_assert(is_base_of<Base,Derived>::value);
static_assert(is_base_of<Base,Far>::value);
static_assert(!is_base_of<Derived,Base>::value);
static_assert(!is_base_of<Base,Else>::value);
static_assert(is_base_of<const Base,volatile Far>::value);
static_assert(is_base_of<Base,Private>::value);
static_assert(is_base_of<Base,Ambiguous>::value);
static_assert(is_base_of<Left,Ambiguous>::value);
static_assert(is_base_of<Incomplete,Incomplete>::value);
static_assert(!is_base_of<Union,Union>::value);
static_assert(!is_base_of<Base,Union>::value);
static_assert(!is_base_of<int,int>::value);
static_assert(!is_base_of<Base&,Derived>::value);
static_assert(!is_base_of<Base,Derived&>::value);
static_assert(!is_base_of<Base*,Derived*>::value);
static_assert(!is_base_of<void,Base>::value);

using Input=std::input_iterator_tag;
using Forward=std::forward_iterator_tag;
using Bidir=std::bidirectional_iterator_tag;
using Random=std::random_access_iterator_tag;
using Output=std::output_iterator_tag;
static_assert(is_base_of<Bidir,Bidir>::value);
static_assert(is_base_of<Bidir,Random>::value);
static_assert(is_base_of<Input,Random>::value);
static_assert(is_base_of<Forward,Bidir>::value);
static_assert(!is_base_of<Random,Bidir>::value);
static_assert(!is_base_of<Input,Output>::value);

using Array=std::vector<int>;
using Map=std::map<int,int>;
using Packed=std::vector<bool>;
using ArrayCategory=std::iterator_traits<Array::iterator>::iterator_category;
using MapCategory=std::iterator_traits<Map::iterator>::iterator_category;
using PackedCategory=std::iterator_traits<Packed::iterator>::iterator_category;
static_assert(is_base_of<Bidir,ArrayCategory>::value);
static_assert(is_base_of<Bidir,MapCategory>::value);
static_assert(!is_base_of<Bidir,PackedCategory>::value);
static_assert(is_base_of<Forward,PackedCategory>::value);

// Actual dependent assertion over the real selected array owner category,
// matching the dependency shape of the original generic JSON iterator.
template<class ArrayOwner> struct CategoryCheck {
    static_assert(std::is_base_of<std::bidirectional_iterator_tag,std::bidirectional_iterator_tag>::value
                  && std::is_base_of<std::bidirectional_iterator_tag,
                     typename std::iterator_traits<typename ArrayOwner::iterator>::iterator_category>::value);
    static constexpr int accepted=42;
};
using TrueArray=CategoryCheck<Array>;
static_assert(TrueArray::accepted==42);

int main() {
    if(!is_base_of<Base,Ambiguous>::value || is_base_of<Base,Else>::value)return 1;
    if(!is_base_of<Bidir,ArrayCategory>::value||!is_base_of<Bidir,MapCategory>::value)return 2;
    if(is_base_of<Bidir,PackedCategory>::value||!is_base_of<Forward,PackedCategory>::value)return 3;
    return TrueArray::accepted;
}
