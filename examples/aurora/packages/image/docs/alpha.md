# Alpha at the edge

An invisible neighbor contributes no color. A fully transparent pair has canonical black RGB, independent of hidden channel values. These examples use linear channels.

```cpp test
import aurora.image;

int main() {
    auto p = aurora::shrink2({14, 39, 1, 0}, {0, 0, 255, 0});
    return (p.r == 0 && p.g == 0 && p.b == 0 && p.a == 0) ? 0 : 1;
}
```

## Why the order of operations matters

Two different nonzero coverages require weighting before dividing. Half-up rounding maps 383/2 to 192.

```cpp test
import aurora.image;

int main() {
    constexpr auto p = aurora::shrink2({255, 0, 0, 255}, {0, 0, 255, 128});
    static_assert(p.r == 170 && p.g == 0 && p.b == 85 && p.a == 192);
}
```
