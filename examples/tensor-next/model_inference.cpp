// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/model.hpp>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iostream>
#include <new>
#include <string_view>
#include <vector>
using namespace cx::tensor;
int main(int argc,char** argv){
    if(argc<2){std::cerr<<"usage: model_inference weights.gguf [token-id ...]\n"
        <<"Independent embedding+dense classifier using token_embd.weight and output.weight.\n";return 2;}
    try{
        std::ifstream file(argv[1],std::ios::binary|std::ios::ate);if(!file){std::cerr<<"Cannot open GGUF weights\n";return 1;}
        const auto end=file.tellg();if(end<0||static_cast<std::uint64_t>(end)>default_max_bytes){std::cerr<<"GGUF file exceeds this example's byte limit\n";return 1;}
        auto image=cx::Buffer::with_size(static_cast<std::size_t>(end));file.seekg(0);if(!image.empty()&&!file.read(reinterpret_cast<char*>(image.bytes().data()),static_cast<std::streamsize>(image.size()))){std::cerr<<"GGUF file read failed\n";return 1;}
        DenseModelNames names;names.embeddings="token_embd.weight";names.output="output.weight";
        DenseModelOptions options;options.output_layout=DenseWeightLayout::output_rows;options.rms_normalize=true;
        auto model=DenseEmbeddingModel::from_gguf(image.bytes(),names,options);if(!model){std::cerr<<model.error().message<<'\n';return 1;}image.clear();
        std::vector<std::size_t> ids;for(int i=2;i<argc;++i){std::string_view text(argv[i]);std::size_t id=0;auto [last,error]=std::from_chars(text.data(),text.data()+text.size(),id);if(error!=std::errc{}||last!=text.data()+text.size()){std::cerr<<"Token IDs must be unsigned decimal integers\n";return 2;}ids.push_back(id);}if(ids.empty())ids.push_back(0);
        auto output=model->infer_tokens(ids);if(!output){std::cerr<<output.error().message<<'\n';return 1;}
        std::cout<<"batch="<<ids.size()<<" hidden="<<model->hidden_size()<<" classes="<<model->output_size()<<'\n';
        for(std::size_t row=0;row<ids.size();++row){std::size_t best=0;float score=-1;
            for(std::size_t column=0;column<model->output_size();++column){auto probability=read_f32(output->probabilities.view(),Shape{row,column});if(!probability){std::cerr<<probability.error().message<<'\n';return 1;}if(!std::isfinite(*probability)){std::cerr<<"Inference produced non-finite probabilities\n";return 1;}if(*probability>score){score=*probability;best=column;}}
            auto logit=read_f32(output->logits.view(),Shape{row,best});if(!logit)return 1;
            std::cout<<"token="<<ids[row]<<" class="<<best<<" probability="<<score<<" logit="<<*logit<<'\n';}
        return 0;
    }catch(const std::bad_alloc&){std::cerr<<"Model example allocation failed\n";return 1;}
}
