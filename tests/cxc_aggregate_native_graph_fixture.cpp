using Selected = decltype(ARG);
Selected item = ARG;
Selected transform(Selected argument) { return argument; }
