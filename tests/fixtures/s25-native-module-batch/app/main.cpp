import sample_alpha;
import sample_beta;
import sample_alpha;

int main() {
    if (alpha_choose(7) != 19) return 1;
    if (alpha_choose(8) != 17) return 2;
    if (beta_choose(7) != 17) return 3;
    if (beta_choose(8) != 19) return 4;
    return 42;
}
