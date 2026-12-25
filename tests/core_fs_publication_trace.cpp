// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/file_transaction.hpp>
#include <cx/fs/watch_changes.hpp>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
int main(int argc,char** argv) {
    using namespace cx::fs;
    assert(argc<=2); const auto dir=(argc==2?std::filesystem::path(argv[1]):std::filesystem::current_path())/"publication";
    assert(std::filesystem::create_directory(dir));
    struct Cleanup {std::filesystem::path dir;~Cleanup(){std::error_code e;std::filesystem::remove_all(dir,e);}} cleanup{dir};
    const auto first=dir/"member.toml", second=dir/"index.json";
    auto a=*cx::Path::native(first), b=*cx::Path::native(second);
    auto read=[](const auto& path) {std::ifstream in(path,std::ios::binary);assert(in);return std::string(std::istreambuf_iterator<char>(in),{});};
    std::ofstream(first)<<"old"; std::ofstream(second)<<"old";
    WatchSet set; assert(set.add(a) && set.add(b));
    ChangeConsumer changes(std::make_unique<NativeChangeSource>(std::move(set)),4);
    auto observe=[&](){assert(changes.collect()==CollectStatus::collected);return changes.take();};
    FileTransaction aborted; assert(aborted.add(a,"shall-not-publish"));
    auto prep=aborted.prepare();assert(prep && prep->entries.at(0).staging_path);
    const auto tmp=prep->entries.at(0).staging_path->native();
    assert(std::filesystem::exists(tmp) && read(first)=="old" && observe().changes.empty());
    auto cancel=aborted.cancel();assert(cancel && cancel->cleaned_temp_count==1 && !std::filesystem::exists(tmp));
    FileTransaction tx; assert(tx.add(a,"version=7") && tx.add(b,"{\"version\":7}"));
    auto staged=tx.prepare();assert(staged && staged->prepared_count==2 && observe().changes.empty());
    auto published=tx.commit();assert(published && published->committed_count==2);
    auto batch=observe();assert(!batch.rescan_required && batch.changes.size()==2);
    for(const auto& entry:batch.changes) assert(entry.before && entry.after && entry.before->path==entry.after->path);
    assert(read(first)=="version=7" && read(second)=="{\"version\":7}");
    assert(std::filesystem::remove(first));auto gone=observe();
    assert(gone.changes.size()==1 && gone.changes[0].before && !gone.changes[0].after);
    assert(observe().changes.empty()); std::ofstream(first)<<"version=8";
    auto back=observe();assert(back.changes.size()==1 && !back.changes[0].before && back.changes[0].after);
    auto updater=open_write(a, WriteMode::update_existing); assert(updater);
    assert(updater->seek(8,SeekOrigin::begin)); const std::byte digit{static_cast<unsigned char>('9')};
    assert(updater->write_some(std::span(&digit,1)) && updater->close());assert(read(first)=="version=9");
    WatchSet limited; assert(limited.add(a) && limited.add(b));
    ChangeConsumer overflow(std::make_unique<NativeChangeSource>(std::move(limited)),1);
    std::ofstream(first,std::ios::app)<<"x";std::ofstream(second,std::ios::app)<<"y";
    assert(overflow.collect()==CollectStatus::rescan_required && overflow.take().rescan_required);
    assert(overflow.collect()==CollectStatus::rescan_required);overflow.acknowledge_rescan();
    assert(overflow.collect()==CollectStatus::collected);
    std::cout<<"staged="<<staged->prepared_count<<" before_publish=0 changed="<<batch.changes.size()
             <<" committed="<<published->committed_count<<" cancelled_temps="<<cancel->cleaned_temp_count<<" rescan=1\n";
}
