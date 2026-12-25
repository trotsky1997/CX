// SPDX-License-Identifier: Apache-2.0
#include "sampling.hpp"
#include "cpu_detail.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
namespace cx::tensor {
Result<Sample> sample(TensorView logits,double u,SamplingOptions options){return detail::guard([&]()->Result<Sample>{
    if(auto status=detail::f32_view(logits);!status)return std::unexpected(status.error());if(logits.layout.shape.size()!=1||!logits.layout.shape[0])return detail::fail(ErrorCode::invalid_shape,"Sampling requires a nonempty rank-one tensor");
    if(!std::isfinite(u)||u<0||u>1)return detail::fail(ErrorCode::invalid_data,"Sampling u must be in [0, 1]");if(!std::isfinite(options.temperature)||options.temperature<0||!std::isfinite(options.top_p)||options.top_p<=0||options.top_p>1)return detail::fail(ErrorCode::invalid_data,"Sampling temperature or top-p is invalid");
    struct Candidate{std::size_t id;double score,weight;};std::vector<Candidate> values;const auto count=logits.layout.shape[0];if(count>default_max_bytes/sizeof(Candidate))return detail::fail(ErrorCode::allocation,"Sampling workspace exceeds its byte budget");values.reserve(count);
    for(std::size_t i=0;i<count;++i){auto value=read_f32(logits,Shape{i});if(!value)return std::unexpected(value.error());if(std::isnan(*value))return detail::fail(ErrorCode::invalid_data,"Sampling logits contain NaN");values.push_back({i,*value,0});}
    std::stable_sort(values.begin(),values.end(),[](const Candidate& a,const Candidate& b){return a.score>b.score;});const auto maximum=values.front().score,inf=std::numeric_limits<double>::infinity();if(maximum==-inf)return detail::fail(ErrorCode::invalid_data,"Sampling logits are all negative infinity");
    if(options.temperature==0)return Sample{values.front().id,1};if(options.top_k&&values.size()>options.top_k)values.resize(options.top_k);
    double total=0;for(auto& value:values){value.weight=maximum==inf?(value.score==inf?1.0:0.0):std::exp((value.score-maximum)/options.temperature);total+=value.weight;}
    // Top-p 1 means no nucleus filtering, even if a rounded cumulative
    // probability reaches 1 before the last positive representable weight.
    if(options.top_p<1.0) {
        std::size_t keep=0;double cumulative=0;
        do{cumulative+=values[keep++].weight/total;}while(keep<values.size()&&cumulative<options.top_p);
        values.resize(keep);total=0;for(const auto& value:values)total+=value.weight;
    }
    // The inclusive endpoint is the last supported token, independent of
    // rounded total or subtraction error; never select zero weight.
    if(u==1.0) {
        for(auto i=values.rbegin();i!=values.rend();++i)
            if(i->weight>0)return Sample{i->id,i->weight/total};
    }
    double threshold=u*total;std::size_t last=0;for(std::size_t i=0;i<values.size();++i)if(values[i].weight>0){last=i;if(threshold<values[i].weight)return Sample{values[i].id,values[i].weight/total};threshold-=values[i].weight;}return Sample{values[last].id,values[last].weight/total};
});}
}
