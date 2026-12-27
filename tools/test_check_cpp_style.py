"""Self-check for check_cpp_style.py. Run: python tools/test_check_cpp_style.py"""

import tempfile
from pathlib import Path

from check_cpp_style import check_comments, check_order

HEADER = """#pragma once
namespace N
{
    class Foo : public Base
    {
    public:
        /**
         * @brief Does A.
         * @param first One.
         */
        void A(int first, const std::map<int, int> &second = {});

        void B(int inherited) override;

        /** @brief Does C. */
        void C();

        /**
         * @param second Documented, after another comment.
         */
        void E(int second);

        void D(int undocumented);

    private:
        int member = 0;
    };
}
"""
SOURCE = """namespace N
{
    void Foo::C()
    {
        if (x)
        {
        }
    }

    void Foo::A(int first, const std::map<int, int> &second)
    {
    }
}
"""

with tempfile.TemporaryDirectory() as directory:
    header, source = Path(directory, "Foo.h"), Path(directory, "Foo.cpp")
    header.write_text(HEADER, encoding="utf-8")
    source.write_text(SOURCE, encoding="utf-8")

    errors = []
    check_comments(header, HEADER, errors)
    assert [e.split(": ", 1)[1] for e in errors] == [
        "A: missing @param second",
        "D: no Doxygen comment",
    ], errors

    errors = []
    check_order(header, source, errors)
    assert len(errors) == 1 and "Foo::A must come before C" in errors[0], errors

print("OK")
