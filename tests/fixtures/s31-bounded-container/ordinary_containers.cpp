// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_static_vec.hpp>
#include <cx/core/scalar_ring.hpp>
#include <cx/core/scalar_matrix.hpp>
#include <cx/core/bounded_buffer.hpp>
#include <cx/core/resource.hpp>

int vector_pushes = 0;
int vector_pops = 0;
int ring_pushes = 0;
int ring_pops = 0;
int matrix_moves = 0;
int buffer_writes = 0;
int buffer_reads = 0;
struct AcquisitionFailure {};
using Block = cx::BoundedBufferBlock<8>;
struct Ledger {
    cx::HeapResource<Block> heap;
    int attempts = 0;
    int acquired = 0;
    int released = 0;
    int mode = 0;
    Block* acquire() {
        ++attempts;
        if (mode == 1) return nullptr;
        if (mode == 2) throw AcquisitionFailure{};
        Block* value = heap.acquire();
        if (value != nullptr) ++acquired;
        return value;
    }
    void release(Block* value) noexcept {
        heap.release(value);
        ++released;
    }
};

int main() {
    // Concrete ordinary Native scalar wrappers, not a Strict wrapper proof.
    cx::ScalarStaticVec v;
    if (!v.try_set_capacity(0) || !v.empty() || !v.full() ||
        v.try_push(1) || v.try_pop().has_value() || v.try_at(0).has_value()) return 1;
    if (!v.try_set_capacity(1) || !v.try_push(9) || v.try_push(10) ||
        v.try_set_capacity(4) || v.size()!=1 || v.try_pop().value()!=9) return 2;
    if (v.try_set_capacity(-1) || v.try_set_capacity(17) || v.capacity()!=1 ||
        !v.try_set_capacity(16)) return 3;
    for (int round = 0; round < 16; ++round) {
        for (int i = 0; i < 16; ++i) {
            if (!v.try_push(i)) return 4;
            ++vector_pushes;
        }
        if (v.size()!=16 || !v.full() || v.try_push(99) ||
            v.try_at(-1).has_value() || v.try_at(16).has_value()) return 5;
        for (int i = 15; i >= 0; --i) {
            auto r = v.try_pop();
            if (!r.has_value() || r.value()!=i) return 6;
            ++vector_pops;
        }
        if (!v.empty() || v.try_pop().has_value()) return 7;
    }
    if (vector_pushes!=256 || vector_pops!=256) return 8;

    cx::ScalarRing ring;
    if (!ring.try_set_capacity(0) || !ring.full() || ring.try_push(1) ||
        ring.try_pop().has_value() || !ring.try_set_capacity(4)) return 9;
    for (int round=0; round<32; ++round) {
        for (int i=0; i<4; ++i) {
            if (!ring.try_push(i)) return 10;
            ++ring_pushes;
        }
        if (ring.try_push(99) || !ring.full() || ring.try_set_capacity(8)) return 11;
        for (int i=0; i<2; ++i) {
            if (ring.try_pop().value()!=i) return 12;
            ++ring_pops;
        }
        for (int i=4; i<6; ++i) {
            if (!ring.try_push(i)) return 13;
            ++ring_pushes;
        }
        if (ring.try_at(-1).has_value() || ring.try_at(4).has_value()) return 14;
        for (int i=0; i<4; ++i) {
            if (ring.try_at(i).value()!=i+2) return 15;
        }
        for (int i=0; i<4; ++i) {
            if (ring.try_pop().value()!=i+2) return 15;
            ++ring_pops;
        }
        if (!ring.empty() || ring.try_pop().has_value()) return 16;
    }
    if (ring_pushes!=192 || ring_pops!=192) return 17;
    if (!ring.try_set_capacity(1) || !ring.try_push(42) || ring.try_push(17) || ring.try_pop().value()!=42) return 18;

    cx::ScalarMatrix matrix;
    if (matrix.capacity()!=16u || matrix.size()!=0u || matrix.transpose()!=0u) return 19;
    if (!matrix.reset(3u,4u,0) || matrix.rows()!=3u || matrix.columns()!=4u || matrix.size()!=12u) return 20;
    for (unsigned row=0u; row<3u; ++row)
        for (unsigned col=0u; col<4u; ++col)
            if (!matrix.set(row,col,static_cast<int>(row*4u+col))) return 21;
    int out=99;
    if (matrix.get(3u,0u,out) || out!=99 || matrix.set(0u,4u,7) ||
        matrix.reset(0u,4u,2) || matrix.reset(4294967295u,2u,2) || matrix.size()!=12u) return 22;
    for (int round=0; round<16; ++round) {
        if (matrix.transpose()!=12u) return 23;
        matrix_moves+=12;
        if (matrix.rows()!=4u || matrix.columns()!=3u) return 24;
        for (unsigned row=0u; row<4u; ++row)
            for (unsigned col=0u; col<3u; ++col)
                if (!matrix.get(row,col,out) || out!=static_cast<int>(col*4u+row)) return 25;
        if (matrix.transpose()!=12u) return 26;
        matrix_moves+=12;
        if (matrix.rows()!=3u || matrix.columns()!=4u) return 27;
        for (unsigned row=0u; row<3u; ++row)
            for (unsigned col=0u; col<4u; ++col)
                if (!matrix.get(row,col,out) || out!=static_cast<int>(row*4u+col)) return 28;
    }
    if (matrix_moves!=384) return 29;

    // Actual allocation hooks, not a count of unrelated runtime heap calls.
    Ledger origin{},destination{};
    using Buffer = cx::BoundedBuffer<8,Ledger>;
    {
        Buffer buffer(origin);
        Buffer other(destination);
        out=99;
        if (!buffer.empty() || buffer.capacity()!=8u || buffer.read(0u,out) || out!=99 ||
            buffer.resize(9u,1) || origin.attempts!=0) return 30;
        origin.mode=1;
        if (buffer.append(17) || !buffer.empty() || origin.attempts!=1 || origin.acquired!=0) return 31;
        origin.mode=2;
        bool failed=false;
        try { (void)buffer.append(17); } catch (const AcquisitionFailure&) { failed=true; }
        if (!failed || !buffer.empty() || origin.attempts!=2 || origin.acquired!=0) return 32;
        origin.mode=0;
        for (int round=0; round<32; ++round) {
            for (int i=0; i<8; ++i) {
                if (!buffer.append(i)) return 33;
                ++buffer_writes;
            }
            if (buffer.size()!=8u || buffer.append(99) || buffer.write(8u,9)) return 34;
            out=99;
            if (buffer.read(8u,out) || out!=99) return 35;
            for (unsigned i=0u; i<8u; ++i) {
                if (!buffer.read(i,out) || out!=static_cast<int>(i)) return 36;
                ++buffer_reads;
            }
            buffer.clear(); // retains the genuine resource allocation
            if (!buffer.empty() || origin.acquired!=1 || origin.attempts!=3) return 37;
        }
        if (!buffer.resize(3u,42) || !other.append(17) || destination.acquired!=1) return 38;
        other=static_cast<Buffer&&>(buffer);
        if (!buffer.empty() || &other.resource()!=&origin || other.size()!=3u ||
            !other.read(2u,out) || out!=42 || destination.released!=1 ||
            origin.attempts!=3 || origin.acquired!=1 || origin.released!=0) return 39;
        other.reset();
        if (!other.empty() || origin.released!=1) return 40;
    }
    if (buffer_writes!=256 || buffer_reads!=256 || origin.acquired!=origin.released ||
        destination.acquired!=destination.released || origin.attempts!=3 || destination.attempts!=1) return 41;
    return 42;
}

