# REL-01: build provenance rules (docs/RELEASING.md "Versions" and "Build provenance").
#
# Included by cmake/Provenance.cmake at configure time for its functions, and run as a script at build time:
#   cmake -DGLANCELOT_PROVENANCE_RUN=ON -DGLANCELOT_PROVENANCE_VERSION=<X.Y.Z-suffix> -DGLANCELOT_PROVENANCE_KIND=<kind>
#         -DGLANCELOT_PROVENANCE_SHA_OVERRIDE=<sha or empty> -DGLANCELOT_PROVENANCE_GIT=<git or empty>
#         -DGLANCELOT_PROVENANCE_SOURCE_DIR=<dir> -DGLANCELOT_PROVENANCE_TEMPLATE=<in> -DGLANCELOT_PROVENANCE_OUTPUT=<cpp>
#         -P cmake/ProvenanceGenerate.cmake
# The build-time run picks up a new commit without a reconfigure. It rewrites the generated file only when the version, SHA,
# kind, SOURCE_DATE_EPOCH or template change, so an ordinary rebuild of the same commit recompiles and relinks nothing.
# The build time is taken once, when the file is written, so every copy of it in one build is the same instant.

# Suffix and kind. An empty kind is inferred from the suffix: -rc.N is rc, -dev.N is dev, none is local. A release is never
# inferred; it is asked for with GLANCELOT_BUILD_KIND=release.
function(glancelot_provenance_resolve_kind out_var suffix kind)
  if(NOT suffix STREQUAL "" AND NOT suffix MATCHES "^-(rc|dev)\\.(0|[1-9][0-9]*)$")
    message(FATAL_ERROR "GLANCELOT_VERSION_SUFFIX is \"${suffix}\"; it must be empty, -rc.N or -dev.N (N a number without leading zeros).")
  endif()
  set(suffix_kind "")
  if(suffix MATCHES "^-rc\\.")
    set(suffix_kind rc)
  elseif(suffix MATCHES "^-dev\\.")
    set(suffix_kind dev)
  endif()
  if(kind STREQUAL "")
    if(suffix_kind STREQUAL "")
      set(kind local)
    else()
      set(kind "${suffix_kind}")
    endif()
  endif()
  if(NOT kind MATCHES "^(release|rc|dev|local)$")
    message(FATAL_ERROR "GLANCELOT_BUILD_KIND is \"${kind}\"; it must be release, rc, dev or local (or empty, to infer it from the suffix).")
  endif()
  if(kind MATCHES "^(rc|dev)$" AND NOT suffix_kind STREQUAL kind)
    message(FATAL_ERROR "A ${kind} build needs GLANCELOT_VERSION_SUFFIX=-${kind}.N; it is \"${suffix}\".")
  endif()
  if(kind MATCHES "^(release|local)$" AND NOT suffix STREQUAL "")
    message(FATAL_ERROR "A ${kind} build has no version suffix; GLANCELOT_VERSION_SUFFIX is \"${suffix}\". Use -DGLANCELOT_BUILD_KIND=${suffix_kind} or clear the suffix.")
  endif()
  set(${out_var} "${kind}" PARENT_SCOPE)
endfunction()

# The files a build reads, as Git pathspecs: an untracked file there can ship. The folders are whole, because a tracked
# source can include or list a file nobody added; translations/ counts only what the CMakeLists.txt glob compiles, since
# notes and scripts live beside the catalogs. scripts/docker_build_args.py has the same list, and its test compares them.
set(GLANCELOT_PROVENANCE_SHIPPED_PATHS app assets cmake include src ui ":(glob,icase)translations/glancelot_*.ts")

# The full commit SHA (lowercase SHA-1 or SHA-256 hex), or "unknown". Git is asked, and only about this source tree: a tree
# vendored inside another repository has no SHA of its own, rather than its host's. An explicit GLANCELOT_GIT_SHA is taken as
# given where Git can't answer (source archives and the Docker build, whose context has no .git). It stays in CMakeCache.txt,
# so in a work tree of its own it is compared with HEAD: release and rc builds fail when they differ, others use HEAD and
# warn. release and rc builds also fail without a SHA, and when the tree differs from HEAD, because the SHA would not
# describe what is built; a dev build warns about that.
function(glancelot_provenance_resolve_sha out_var kind override git source_dir)
  set(sha "")
  set(reason "")
  if(NOT override STREQUAL "")
    glancelot_provenance_is_full_sha(override_ok "${override}")
    if(NOT override_ok)
      message(FATAL_ERROR "GLANCELOT_GIT_SHA is \"${override}\"; it must be a full 40- or 64-character hexadecimal commit SHA.")
    endif()
    string(TOLOWER "${override}" override)
  endif()
  if(git STREQUAL "" OR git MATCHES "-NOTFOUND$")
    set(reason "Git was not found")
  else()
    execute_process(COMMAND "${git}" -C "${source_dir}" rev-parse --show-toplevel
      RESULT_VARIABLE top_result OUTPUT_VARIABLE top ERROR_VARIABLE top_error
      OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_STRIP_TRAILING_WHITESPACE)
    if(NOT top_result STREQUAL "0")
      set(reason "${source_dir} is not a Git work tree (${top_result}: ${top_error})")
    else()
      file(REAL_PATH "${top}" top_real)
      file(REAL_PATH "${source_dir}" source_real)
      if(CMAKE_HOST_WIN32)
        string(TOLOWER "${top_real}" top_real)
        string(TOLOWER "${source_real}" source_real)
      endif()
      if(NOT top_real STREQUAL source_real)
        set(reason "${source_dir} is inside the Git work tree ${top}, not the root of its own")
      else()
        execute_process(COMMAND "${git}" -C "${source_dir}" rev-parse --verify "HEAD^{commit}"
          RESULT_VARIABLE head_result OUTPUT_VARIABLE head ERROR_VARIABLE head_error
          OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_STRIP_TRAILING_WHITESPACE)
        string(TOLOWER "${head}" head)
        glancelot_provenance_is_full_sha(head_ok "${head}")
        if(head_result STREQUAL "0" AND head_ok)
          set(sha "${head}")
          if(NOT override STREQUAL "" AND NOT override STREQUAL head)
            set(stale "GLANCELOT_GIT_SHA is ${override}, but HEAD of this source tree is ${head}.")
            if(kind MATCHES "^(release|rc)$")
              message(FATAL_ERROR "This ${kind} build would record the wrong commit: ${stale} "
                "The value may be left over in CMakeCache.txt; clear it with -UGLANCELOT_GIT_SHA.")
            endif()
            message(WARNING "${stale} This ${kind} build records HEAD. Clear the old value with -UGLANCELOT_GIT_SHA.")
          endif()
          if(NOT kind STREQUAL "local")
            glancelot_provenance_check_clean("${kind}" "${git}" "${source_dir}")
          endif()
        else()
          set(reason "git rev-parse HEAD failed (${head_result}: ${head_error})")
        endif()
      endif()
    endif()
  endif()
  if(sha STREQUAL "" AND NOT override STREQUAL "")
    # A checkout whose Git refuses to answer (another owner, no commit yet) can't show the value is still right.
    if(kind MATCHES "^(release|rc)$" AND EXISTS "${source_dir}/.git" AND NOT reason STREQUAL "Git was not found")
      message(FATAL_ERROR "This ${kind} build can't compare GLANCELOT_GIT_SHA with HEAD: ${reason}.")
    endif()
    set(sha "${override}")
  endif()
  if(sha STREQUAL "")
    if(kind MATCHES "^(release|rc)$")
      message(FATAL_ERROR "This ${kind} build must record its Git SHA, and none could be determined: ${reason}. "
        "Build from a Git checkout, or pass the commit with -DGLANCELOT_GIT_SHA=<full SHA>.")
    endif()
    set(sha unknown)
  endif()
  set(${out_var} "${sha}" PARENT_SCOPE)
endfunction()

# Tracked files, and untracked files under GLANCELOT_PROVENANCE_SHIPPED_PATHS. Build trees, tests and notes beside the
# sources don't count. Ignored files do, since a CMake glob doesn't know .gitignore. No optional locks, so a build never
# touches the index of a checkout that another Git command is using.
function(glancelot_provenance_check_clean kind git source_dir)
  execute_process(COMMAND "${git}" --no-optional-locks -C "${source_dir}" status --porcelain --untracked-files=no
    RESULT_VARIABLE status_result OUTPUT_VARIABLE changes ERROR_VARIABLE status_error
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_STRIP_TRAILING_WHITESPACE)
  execute_process(COMMAND "${git}" -C "${source_dir}" ls-files --others -- ${GLANCELOT_PROVENANCE_SHIPPED_PATHS}
    RESULT_VARIABLE others_result OUTPUT_VARIABLE others ERROR_VARIABLE others_error
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_STRIP_TRAILING_WHITESPACE)
  # Git reports no change in a file that is marked assume-unchanged (a small letter) or skip-worktree (S).
  execute_process(COMMAND "${git}" -C "${source_dir}" ls-files -v
    RESULT_VARIABLE marked_result OUTPUT_VARIABLE marked ERROR_VARIABLE marked_error
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_STRIP_TRAILING_WHITESPACE)
  string(REGEX MATCHALL "\n[a-zS] [^\n]*" marked "\n${marked}")
  string(CONCAT marked ${marked})
  set(problem "")
  if(NOT status_result STREQUAL "0")
    string(APPEND problem "git status failed (${status_result}: ${status_error}), so the tree can't be shown to match HEAD. ")
  elseif(NOT changes STREQUAL "")
    string(APPEND problem "tracked files differ from HEAD, so its SHA does not describe what is built:\n${changes}\n")
  endif()
  if(NOT others_result STREQUAL "0")
    string(APPEND problem "git ls-files failed (${others_result}: ${others_error}), so untracked files can't be ruled out. ")
  elseif(NOT others STREQUAL "")
    string(APPEND problem "untracked files that can end up in the build are not in HEAD:\n${others}\n")
  endif()
  if(NOT marked_result STREQUAL "0")
    string(APPEND problem "git ls-files -v failed (${marked_result}: ${marked_error}), so files that Git doesn't check can't be ruled out. ")
  elseif(NOT marked STREQUAL "")
    string(APPEND problem "Git was told not to check files (git update-index --no-assume-unchanged or --no-skip-worktree ends that):${marked}\n")
  endif()
  if(problem STREQUAL "")
    return()
  endif()
  if(kind MATCHES "^(release|rc)$")
    message(FATAL_ERROR "This ${kind} build needs a clean tree: ${problem}Commit, restore or remove them, then build again.")
  endif()
  message(WARNING "This ${kind} build should have a clean tree: ${problem}")
endfunction()

# CMake regular expressions have no {n} quantifier: a full SHA is 40 (SHA-1) or 64 (SHA-256) hexadecimal digits.
function(glancelot_provenance_is_full_sha out_var value)
  string(LENGTH "${value}" length)
  if(value MATCHES "^[0-9a-fA-F]+$" AND (length EQUAL 40 OR length EQUAL 64))
    set(${out_var} TRUE PARENT_SCOPE)
  else()
    set(${out_var} FALSE PARENT_SCOPE)
  endif()
endfunction()

# Writes the generated translation unit when its inputs changed. Sets <out_var> to TRUE when it wrote.
function(glancelot_provenance_write out_var template output version sha kind)
  file(SHA256 "${template}" template_hash)
  string(SUBSTRING "${template_hash}" 0 16 template_hash)
  set(epoch "$ENV{SOURCE_DATE_EPOCH}")
  if(NOT epoch STREQUAL "" AND NOT epoch MATCHES "^[0-9]+$")
    message(FATAL_ERROR "SOURCE_DATE_EPOCH is \"${epoch}\"; it must be a whole number of seconds since 1970-01-01 UTC.")
  endif()
  # No ";" in the key: file(STRINGS) would return it escaped, and the key would never match.
  set(key "version=${version}|sha=${sha}|kind=${kind}|epoch=${epoch}|template=${template_hash}")
  set(previous "")
  if(EXISTS "${output}")
    file(STRINGS "${output}" previous_lines REGEX "^// provenance-key: " LIMIT_COUNT 1)
    string(REPLACE "// provenance-key: " "" previous "${previous_lines}")
  endif()
  if(previous STREQUAL key)
    set(${out_var} FALSE PARENT_SCOPE)
    return()
  endif()
  # string(TIMESTAMP) honours SOURCE_DATE_EPOCH, for reproducible builds.
  string(TIMESTAMP GLANCELOT_PROVENANCE_BUILT_AT "%Y-%m-%dT%H:%M:%SZ" UTC)
  set(GLANCELOT_PROVENANCE_KEY "${key}")
  set(GLANCELOT_PROVENANCE_VERSION "${version}")
  set(GLANCELOT_PROVENANCE_SHA "${sha}")
  set(GLANCELOT_PROVENANCE_KIND "${kind}")
  configure_file("${template}" "${output}" @ONLY NEWLINE_STYLE LF)
  set(${out_var} TRUE PARENT_SCOPE)
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE AND GLANCELOT_PROVENANCE_RUN)
  if(NOT GLANCELOT_PROVENANCE_KIND MATCHES "^(release|rc|dev|local)$")
    message(FATAL_ERROR "GLANCELOT_PROVENANCE_KIND is \"${GLANCELOT_PROVENANCE_KIND}\"; configure resolves it before the build.")
  endif()
  glancelot_provenance_resolve_sha(run_sha "${GLANCELOT_PROVENANCE_KIND}" "${GLANCELOT_PROVENANCE_SHA_OVERRIDE}"
    "${GLANCELOT_PROVENANCE_GIT}" "${GLANCELOT_PROVENANCE_SOURCE_DIR}")
  glancelot_provenance_write(run_wrote "${GLANCELOT_PROVENANCE_TEMPLATE}" "${GLANCELOT_PROVENANCE_OUTPUT}"
    "${GLANCELOT_PROVENANCE_VERSION}" "${run_sha}" "${GLANCELOT_PROVENANCE_KIND}")
  if(run_wrote)
    message(STATUS "Glancelot provenance: ${GLANCELOT_PROVENANCE_VERSION} (${GLANCELOT_PROVENANCE_KIND}, ${run_sha})")
  endif()
endif()
