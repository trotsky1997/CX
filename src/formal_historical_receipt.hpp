// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "formal_receipt_text.hpp"
#include "formal_report_json.hpp"

namespace cx::formal {
// One immutable counted JSON source borrow. Only read_historical_receipt
// populates it; no move/copy can invalidate Document's owned-source view.
// Public projection fields are historical display/context only, not proof.
class HistoricalReceipt {
    Text raw_;
    formal_json::Document doc_;
    bool valid_=false;
    friend bool read_historical_receipt(const Text&,HistoricalReceipt&,Text&);
public:
    HistoricalReceipt()=default;
    HistoricalReceipt(const HistoricalReceipt&)=delete;
    HistoricalReceipt& operator=(const HistoricalReceipt&)=delete;
    HistoricalReceipt(HistoricalReceipt&&)=delete;
    HistoricalReceipt& operator=(HistoricalReceipt&&)=delete;
    const formal_json::Document& doc()const noexcept{return doc_;}
    formal_json::Node root()const noexcept{return valid_?doc_.root():formal_json::missing;}
    bool valid()const noexcept{return valid_;}
    Text path,schema,operation,status,compiler,directory,sdk_root,sysroot,scope,proof_schema,proof_status,reason,graph_identity;
    Texts sources,context_argv;
    int exit_code=2,edition=0;
    bool scoped_recorded=false;
};

// Shared presentation-only contract checks for the actual scoped proof and
// optional historical graph. Fresh observation requires the current revision2 graph.
bool validate_rule_graph(const formal_json::Document&,formal_json::Node proof,Text& reason,Text* identity=nullptr);
bool validate_formal_proof(const formal_json::Document&,formal_json::Node proof,Text& reason,Text* graph_identity=nullptr,bool fresh=false);

// Reads only the explicit local receipt, never referenced source, compiler,
// SDK, report or object paths. Relocated copies retain recorded context.
bool read_historical_receipt(const Text& input,HistoricalReceipt& out,Text& reason);
// Same physical local-file boundary for bounded read-only documents.
// Does not open any embedded path or confer proof authority.
bool read_historical_input(const Text& input,Text& canonical,Text& bytes,Text& reason,std::size_t maximum);
// Exact recorded context comparability, not present source identity, cached
// proof, execution equivalence, or any form of current admission.
bool comparable_historical_receipts(const HistoricalReceipt&,const HistoricalReceipt&,Text& reason);
}
