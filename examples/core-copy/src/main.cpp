// SPDX-License-Identifier: Apache-2.0
import cx.core;

int main() {
    auto directory = cx::Path::from_utf8("资料");
    auto leaf = cx::Path::from_utf8("copy.bin");
    if (!directory || !leaf) return 1;
    auto joined = directory->join(*leaf);
    if (!joined) return 2;
    auto text = joined->to_text();
    if (!text || (text->utf8().compare("资料/copy.bin") != 0 && text->utf8().compare("资料\\copy.bin") != 0))
        return 3;

    auto source = cx::Buffer::with_size(7);
    auto destination = cx::Buffer::with_size(7);
    auto scratch = cx::Buffer::with_size(3);
    {
        auto input = source.bytes();
        for (decltype(input.size()) i = 0; i < input.size(); ++i)
            input[i] = static_cast<cx::MutableBytes::element_type>(i + 1);
    }
    {
        const cx::Buffer &input_owner = source;
        cx::io::SpanReader reader(input_owner.bytes());
        cx::io::SpanWriter writer(destination.bytes());
        auto copied = cx::io::transfer(reader, writer, scratch.bytes());
        if (!copied || copied->consumed != 7 || copied->accepted != 7 ||
            copied->completion != cx::io::TransferCompletion::eof ||
            reader.position() != 7 || writer.position() != 7) return 4;
    }
    const cx::Buffer &input_owner = source;
    const cx::Buffer &output_owner = destination;
    auto input = input_owner.bytes();
    auto output = output_owner.bytes();
    for (decltype(input.size()) i = 0; i < input.size(); ++i)
        if (input[i] != output[i]) return 5;
    return 0;
}
