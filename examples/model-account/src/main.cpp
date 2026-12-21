import std;
import cx.model;

struct Account {
    std::string handle;
    int level;
    static constexpr auto cx_fields() {
        using namespace cx::model;
        return fields(field<&Account::handle>("handle").length(2, 12),
                      field<&Account::level>("level").range(1, 40));
    }
};

int main() {
    auto r = cx::model::validate_json<Account>(R"({"handle":"Ada","level":4})");
    if (!r) return 1;
    std::cout << r->handle << " " << r->level << "\n";
    auto bad = cx::model::validate_json<Account>(R"({"level":81})");
    if (bad || bad.error().errors.size() != 2) return 2;
    std::cout << bad.error().json() << "\n";
}
