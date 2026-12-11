# SPDX-License-Identifier: MIT
# Seed Godot import options for the bundled HD sheets before its first scan.
file(GLOB sheets "${PROJECT_DIR}/art/characters/*_hd.png"
                "${PROJECT_DIR}/art/characters/*_hd_team_mask.png")
set(compression 3)
if(ANDROID_TEXTURES)
    set(compression 2)
endif()
foreach(sheet IN LISTS sheets)
    file(WRITE "${sheet}.import"
        "[remap]\nimporter=\"texture\"\ntype=\"CompressedTexture2D\"\n\n[params]\n"
        "compress/mode=${compression}\nmipmaps/generate=true\ndetect_3d/compress_to=0\n"
        "process/fix_alpha_border=false\n")
endforeach()
