function(b64_apply_sanitizers tgt)
  if(B64_SANITIZE)
    target_compile_options(${tgt} PRIVATE -fsanitize=address,undefined
      -fno-sanitize-recover=all -fno-omit-frame-pointer)
    target_link_options(${tgt} PRIVATE -fsanitize=address,undefined)
  endif()
endfunction()
