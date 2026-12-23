# throng_embed_text(<file> <space> <function> <out>): writes a C++ source where `std::string_view throng::<space>::<function>()` gives back the
# text of <file>. Built again whenever the file changes.
function(throng_embed_text file space function out)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
    file(READ "${file}" hex HEX)
    string(REGEX REPLACE "0d0a" "0a" hex "${hex}") # the same text whatever the line endings
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    file(CONFIGURE OUTPUT "${out}" @ONLY CONTENT "#include <string_view>
namespace throng::@space@ {
std::string_view @function@();
static constexpr char kText[] = {@bytes@0};
std::string_view @function@() { return {kText, sizeof kText - 1}; }
}
")
endfunction()
