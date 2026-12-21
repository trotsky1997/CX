export module relay.native;

export int classify(int& x) { return ++x; }
export int classify(const int& x) { return x + 2; }
export int classify(int&& x) { return x + 3; }

export template<class T> int change(T& value) { return ++value; }
export template<class T> int inspect_handle(const T& item) {
    return item ? item->value : -1;
}
export template<class T> int take(T item, bool fail) {
    auto code = inspect_handle(item);
    if (fail) throw code;
    return code;
}
