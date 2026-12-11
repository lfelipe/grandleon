# SPDX-License-Identifier: MIT
# Seed Godot import options for the bundled HD sheets before its first scan.
file(GLOB sheets "${PROJECT_DIR}/art/characters/*_hd.png"
                "${PROJECT_DIR}/art/characters/*_hd_team_mask.png")
# Godot 4.x compress/mode: 2 = VRAM Compressed (BPTC/S3TC on PC), 4 = Basis Universal.
set(compression 4)
foreach(sheet IN LISTS sheets)
    set(size_limit 0)
    if(sheet MATCHES "_hd_team_mask\\.png$")
        set(size_limit 512)
    elseif(ANDROID_TEXTURES)
        set(size_limit 1024)
    endif()
    set(import_path "${sheet}.import")
    set(desired_mode "compress/mode=${compression}")
    set(desired_limit "process/size_limit=${size_limit}")
    set(needs_write TRUE)
    if(EXISTS "${import_path}")
        file(READ "${import_path}" existing_import)
        string(FIND "${existing_import}" "${desired_mode}" mode_pos)
        string(FIND "${existing_import}" "${desired_limit}" limit_pos)
        string(FIND "${existing_import}" "process/fix_alpha_border=true" alpha_pos)
        if(NOT mode_pos EQUAL -1 AND NOT limit_pos EQUAL -1 AND NOT alpha_pos EQUAL -1)
            set(needs_write FALSE)
        endif()
    endif()
    if(needs_write)
        file(WRITE "${import_path}"
            "[remap]\nimporter=\"texture\"\ntype=\"CompressedTexture2D\"\n\n[params]\n"
            "${desired_mode}\nmipmaps/generate=true\ndetect_3d/compress_to=0\n"
            "process/fix_alpha_border=true\n${desired_limit}\n")
    endif()
endforeach()
