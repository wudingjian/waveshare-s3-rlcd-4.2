#include <iostream>
#include <string>
#include <vector>
#include "memos_text.h"

struct Case {
    const char* input;
    const char* expected;
    bool preserve_ordered_lists = false;
};

int main() {
    const std::vector<Case> cases = {
        {"Hello **world** and _test_!", "Hello world and test!"},
        {"![alt](https://img) [link text](https://example.com) end", "link text end"},
        {"# Heading\n\n- item one\n- item two\n1. three", "Heading\nitem one\nitem two\nthree"},
        {"**bold** ~~strike~~ `code` normal", "bold strike code normal"},
        {"```\n**not bold** [x](url)\n```\nplain", "not bold x\nplain"},
        {"Hello <b>world</b><br>next [mail](mailto:a@b.com)", "Hello world\nnext mail"},
        {"Hi \xF0\x9F\x98\x80 \xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD test", "Hi test"},
        {"file_name and __bold__", "file_name and bold"},
        {"<https://example.com> Visit <mailto:a@b.com>", "Visit a@b.com"},
        {"2*3 = 6 and a_b", "2*3 = 6 and a_b"},
        {"`a_b` and **x**", "a_b and x"},
        {"> quoted\n- [x] done\n- [ ] later\n\n---", "quoted\ndone\nlater"},
        {"## Title ##", "Title"},
        {"a &amp; b &lt; c &nbsp; d", "a & b < c d"},
        {"one\r\ntwo\r\nthree", "one\ntwo\nthree"},
        {"![img](x)word", "word"},
        {"[**bold link**](https://x)", "bold link"},
        {"\\*literal\\* and 中文", "*literal* and 中文"},
        {"数学作业：认真完成一张试卷(第三单元)", "数学作业：认真完成一张试卷(第三单元)"},
        {"first   line  \n\n\n\nsecond line", "first line\nsecond line"},
        {"  leading spaces  \n  next line  ", "leading spaces\nnext line"},
        {"1. one\n2) two\n- bullet\n3、three", "1. one\n2) two\nbullet\n3、three", true},
    };

    int failed = 0;
    for (std::size_t i = 0; i < cases.size(); ++i) {
        const std::string actual = memos_text::MarkdownToPlainText(
            cases[i].input, cases[i].preserve_ordered_lists);
        if (actual != cases[i].expected) {
            std::cerr << "case " << i << " failed\n  expected: [" << cases[i].expected
                      << "]\n  actual:   [" << actual << "]\n";
            ++failed;
        }
    }
    std::cout << (cases.size() - static_cast<std::size_t>(failed)) << "/" << cases.size()
              << " cases passed\n";
    return failed == 0 ? 0 : 1;
}
