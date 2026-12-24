// SPDX-License-Identifier: Apache-2.0
#include "catalog_homebrew_formula_sources.hpp"

#include <cassert>

using namespace cx::upstream_native;
using cx::string;

int main() {
    CollectionInput input;
    input.registry = "homebrew/core";
    input.snapshot = "source-fixture";
    input.documents["Formula/a/alpha.rb"] = R"ruby(class Alpha < Formula
  desc "Alpha # tools"
  homepage "https://example.invalid/alpha"
  url "https://example.invalid/alpha-1.2.3.tar.gz"
  version "1.2.4"
  license "MIT"
  revision 2
  depends_on "zlib"
  depends_on "cmake" => :build
  depends_on "check" => [:test, :optional]
  on_macos do
    on_arm do
      depends_on "libfoo" => :recommended
    end
  end
  head do
    url "https://example.invalid/head.git"
  end
  resource "extra" do
    url "https://example.invalid/extra-9.9.tar.gz"
  end
  bottle do
    sha256 "abc"
  end
  def install
    depends_on "ignored"
  end
end
)ruby";
    input.documents["Formula/b/beta.rb"] = R"ruby(class Beta < Formula
  desc "Beta"
  url "https://example.invalid/releases/v2.8.1.tar.gz"
  license "BSD-3-Clause"
  on_linux do
    on_intel do
      depends_on "libbar"
    end
  end
end
)ruby";
    input.documents["Formula/d/dynamic.rb"] = R"ruby(class Dynamic < Formula
  desc "Dynamic"
  url "https://example.invalid/#{release}.tar.gz"
  depends_on computed_dependency
end
)ruby";
    input.documents["Formula/p/partial.rb"] = R"ruby(class Partial < Formula
  version "3.0"
  license license_expression
  if something
    depends_on "hidden"
  end
  depends_on "visible"
end
)ruby";
    input.documents["Casks/a/alpha.rb"] = "class Other < Formula\n  version '9.0'\nend\n";
    input.documents["Formula/../escape.rb"] = "class Escape < Formula\n  version '9.0'\nend\n";
    const CollectionResult result = collect_homebrew_formula_sources(input);
    assert(result.records.is_array());
    assert(result.records.size() == 3);
    assert(result.coverage.is_object());
    assert(result.issues.is_array());
    bool alpha = false, beta = false, partial = false;
    for (const auto& record : result.records) {
        const string text = record.dump();
        if (text.find("Formula/a/alpha.rb") != string::npos) {
            alpha = true;
            assert(text.find("1.2.4") != string::npos);
            assert(text.find("literal") != string::npos);
            assert(text.find("Alpha # tools") != string::npos);
            assert(text.find("recommended") != string::npos);
            assert(text.find("on_macos") != string::npos);
            assert(text.find("on_arm") != string::npos);
            assert(text.find("cmake") != string::npos);
            assert(text.find("ignored") == string::npos);
            assert(text.find("extra-9.9") == string::npos);
        } else if (text.find("Formula/b/beta.rb") != string::npos) {
            beta = true;
            assert(text.find("2.8.1") != string::npos);
            assert(text.find("\"url\"") != string::npos);
            assert(text.find("on_linux") != string::npos);
            assert(text.find("on_intel") != string::npos);
        } else if (text.find("Formula/p/partial.rb") != string::npos) {
            partial = true;
            assert(text.find("visible") != string::npos);
            assert(text.find("hidden") == string::npos);
        }
    }
    assert(alpha && beta && partial);
    const string issues = result.issues.dump();
    assert(issues.find("Formula/d/dynamic.rb") != string::npos);
    assert(issues.find("homebrew_unresolved_version") != string::npos);
    assert(issues.find("homebrew_dynamic_metadata") != string::npos);
    assert(issues.find("Formula/p/partial.rb") != string::npos);
    assert(issues.find("homebrew_unsupported_source") != string::npos);

    CollectionInput edge;
    edge.registry = "homebrew/core";
    edge.snapshot = "edge-fixture";
    edge.documents["Formula/f/foo@2.rb"] = R"ruby(class FooAT2 < Formula
  stable do
    url 'https://example.invalid/foo-2.7.0.tar.xz'
  end
end
)ruby";
    edge.documents["Formula/m/moving.rb"] = R"ruby(class Moving < Formula
  url "https://example.invalid/archive/main.tar.gz"
end
)ruby";
    edge.documents["Formula/n/not_formula.rb"] = "class NotFormula < Object\n  version '1.0'\nend\n";
    const CollectionResult second = collect_homebrew_formula_sources(edge);
    assert(second.records.size() == 1);
    assert(second.records.dump().find("foo@2") != string::npos);
    assert(second.records.dump().find("2.7.0") != string::npos);
    assert(second.issues.dump().find("homebrew_missing_formula_class") != string::npos);
    assert(second.issues.dump().find("homebrew_unresolved_version") != string::npos);
    return 0;
}
