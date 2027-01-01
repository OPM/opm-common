#!/bin/bash

if test -z "$BTYPES"
then
  source $TOOLCHAIN_DIR/build-configurations.sh
fi

declare -A configurations
declare -A configurations_build_type

declare -A EXTRA_MODULE_FLAGS
EXTRA_MODULE_FLAGS[opm-simulators]="-DBUILD_FLOW_VARIANTS=ON -DOPM_ENABLE_PYTHON=ON -DBUILD_FLOW_POLY_GRID=ON -DBUILD_FLOW_ALU_GRID=ON"
EXTRA_MODULE_FLAGS[opm-common]="-DOPM_ENABLE_PYTHON=ON -DOPM_ENABLE_EMBEDDED_PYTHON=ON -DOPM_INSTALL_PYTHON=ON"

# Parse a requested revision from the trigger comment.
# Leaves parsed_revision empty when the module was not specified.
function parse_requested_revision {
  local module=$1
  local requested
  local remainder
  parsed_revision=

  if [[ ${ghprbCommentBody:-} =~ (^|[[:space:]])${module}=([^[:space:]]*) ]]
  then
    requested=${BASH_REMATCH[2]}
    remainder=${ghprbCommentBody#*"${BASH_REMATCH[0]}"}
    if grep -qiF "$module=" <<< "$remainder"
    then
      echo "Multiple $module revisions specified" >&2
      exit 1
    fi
    if [[ -n ${absolute_revisions:-} ]]
    then
      if [[ -z $requested ]]
      then
        echo "Invalid $module revision: a ref is required after $module=" >&2
        exit 1
      fi
      if [[ $requested == -* ]] || ! git check-ref-format --branch "$requested" >/dev/null 2>&1
      then
        echo "Invalid $module revision '$requested': expected a branch, tag, or commit" >&2
        exit 1
      fi
      parsed_revision=$requested
    else
      if [[ ! $requested =~ ^[1-9][0-9]*$ ]]
      then
        echo "Invalid $module PR number '$requested': expected a positive integer" >&2
        exit 1
      fi
      parsed_revision=pull/$requested/merge
    fi
  elif grep -qiF "$module=" <<< "${ghprbCommentBody:-}"
  then
    echo "Invalid $module trigger: use $module= as a standalone lowercase token" >&2
    exit 1
  fi
}

# Parse revisions from trigger comment and setup arrays
# Depends on: 'upstreams', upstreamRev',
#             'downstreams', 'downstreamRev',
#             'ghprbCommentBody',
#             'CONFIGURATIONS', 'TOOLCHAINS'
function parseRevisions {
  local module
  local -A dependencies=()
  for upstream in ${upstreams[*]}
  do
    dependencies[$upstream]=1
    parse_requested_revision "$upstream"
    if [[ -n $parsed_revision ]]
    then
      upstreamRev[$upstream]=$parsed_revision
    fi
  done
  for downstream in ${downstreams[*]}
  do
    dependencies[$downstream]=1
    parse_requested_revision "$downstream"
    if [[ -n $parsed_revision ]]
    then
      if ! grep -q "with downstreams" <<< $ghprbCommentBody
      then
        echo "Requested $downstream revision, but this build did not enable downstreams" >&2
        exit 1
      fi
      downstreamRev[$downstream]=$parsed_revision
    fi
  done
  for module in opm-common opm-grid opm-simulators opm-upscaling
  do
    if [[ -z ${dependencies[$module]:-} ]]
    then
      parse_requested_revision "$module"
      if [[ -n $parsed_revision ]]
      then
        echo "Requested $module revision, but this job does not fetch $module as a dependency" >&2
        exit 1
      fi
    fi
  done

  # Default to a serial build if no types are given
  if test -z "$BTYPES"
  then
    BTYPES="serial"
  fi

  # Convert to arrays for easy looping
  declare -a BTYPES_ARRAY
  for btype in $BTYPES
  do
    BTYPES_ARRAY=(${BTYPES_ARRAY[*]} $btype)
  done
  TOOLCHAIN_ARRAY=($CMAKE_TOOLCHAIN_FILES)
  CONFIG_BTYPE_ARRAY=($BUILD_CONFIGS)
  for index in ${!BTYPES_ARRAY[*]}
  do
    key=${BTYPES_ARRAY[$index]}
    data=${TOOLCHAIN_ARRAY[$index]}
    bdata=${CONFIG_BTYPE_ARRAY[$index]}
    configurations[$key]=$data
    configurations_build_type[$key]=$bdata
  done
}

# Print revisions and configurations
# $1 = Name of main module
# Depends on: 'upstreams', upstreamRev',
#             'downstreams', 'downstreamRev',
#             'ghprbCommentBody',
#             'configurations', 'sha1'
function printHeader {
  echo -e "Repository revisions:"
  for upstream in ${upstreams[*]}
  do
    echo -e "\t   [upstream] $upstream=${upstreamRev[$upstream]}"
  done
  echo -e "\t[main module] $1=$sha1"
  if grep -q "with downstreams" <<< $ghprbCommentBody
  then
    for downstream in ${downstreams[*]}
    do
      echo -e "\t [downstream] $downstream=${downstreamRev[$downstream]}"
    done
  fi

  echo "Configurations to process:"
  for conf in ${!configurations[@]}
  do
    echo -e "\t$conf=${configurations[$conf]}"
  done
}

# $1 = Additional cmake parameters
# $2 = 0 to build and install module, 1 to build and test module
# $3 = Source root of module to build
function build_module {
  CMAKE_PARAMS="$1"
  DO_TEST_FLAG="$2"
  MOD_SRC_DIR="$3"
  mkdir -p $PWD/doc/doxygen
  cmake "$MOD_SRC_DIR" \
        -DCMAKE_BUILD_TYPE=${configurations_build_type[$configuration]} \
        -DBUILD_TESTING=$DO_TEST_FLAG \
        -DCMAKE_TOOLCHAIN_FILE=${configurations[$configuration]} \
        -DOPM_DOXYGEN_LOG_FILE=$PWD/doc/doxygen/Warnings.log \
        $CMAKE_PARAMS
  test $? -eq 0 || exit 1
  if test $DO_TEST_FLAG -eq 1
  then

    pushd "$CWD"
    cd "$MOD_SRC_DIR"
    if test -x "./jenkins/pre-build.sh"; then
        echo "Running pre-build script"
        if ! "./jenkins/pre-build.sh"; then
            exit 1
        fi
    else
        echo "No pre-build script detected"
    fi
    popd

    if [ ! -z $BUILDTHREADS ]
    then
      cmake --build . -- -j$BUILDTHREADS
    else
      cmake --build .
    fi
    test $? -eq 0 || exit 2
    TESTTHREADS=${TESTTHREADS:-1}
    if test -n "${CTEST_TIMEOUT}"
    then
      TIMEOUT="--timeout ${CTEST_TIMEOUT}"
    else
      TIMEOUT=""
    fi

    ctest -T Test --no-compress-output -j$TESTTHREADS -LE "gpu_.*" ${TIMEOUT}

    # Convert to junit format
    $WORKSPACE/deps/opm-common/jenkins/convert.py -x $WORKSPACE/deps/opm-common/jenkins/conv.xsl -t . > testoutput.xml

    if ! grep -q "with downstreams" <<< $ghprbCommentBody
    then
      # Add configuration name
      sed -e "s/classname=\"TestSuite\"/classname=\"${configuration}\"/g" testoutput.xml > $WORKSPACE/$configuration/testoutput.xml
    fi
  else
    if [ ! -z $BUILDTHREADS ]
    then
      cmake --build . --target install -- -j$BUILDTHREADS
    else
      cmake --build . --target install
    fi
    test $? -eq 0 || exit 3
  fi
}

# $1 = Name of module
# $2 = git-rev to use for module
function clone_module {
  local repo_root=${OPM_REPO_ROOT:-git@github.com:OPM}
  mkdir -p "$WORKSPACE/deps/$1" || exit 1
  pushd "$WORKSPACE/deps/$1" || exit 1
  if ! test -e .git
  then
    git init . || exit 1
  fi
  if git remote get-url origin >/dev/null 2>&1
  then
    git remote set-url origin "$repo_root/$1" || exit 1
  else
    git remote add origin "$repo_root/$1" || exit 1
  fi
  if ! git fetch --depth 1 -- origin "$2"
  then
    echo "Failed to fetch $1 revision '$2'; check that the PR or ref exists" >&2
    exit 1
  fi
  if ! git checkout -B branch_to_build FETCH_HEAD
  then
    echo "Failed to check out $1 revision '$2'" >&2
    exit 1
  fi
  git log HEAD -1 || exit 1
  popd
  if [[ "$2" == pull/*/merge ]]
  then
    check_merge_base $1 "$WORKSPACE/deps/$1" origin "$2"
  fi
}

# $1 = Name of module
# $2 = Pull request merge ref, pull/<number>/merge
# Sets pr_target to the target branch of the pull request on GitHub, or
# pr_target_failure to why it could not be looked up.
function lookup_pr_target {
  local number=${2#pull/}
  local url="${OPM_GITHUB_API:-https://api.github.com/repos/OPM}/$1/pulls/${number%/merge}"
  local auth=()
  local response
  local status
  local tool
  pr_target=
  pr_target_failure=
  for tool in curl python3
  do
    if ! command -v $tool > /dev/null
    then
      pr_target_failure="$tool is not installed in the build image"
      return
    fi
  done
  test -n "${GITHUB_TOKEN:-}" && auth=(-H "Authorization: Bearer $GITHUB_TOKEN")
  if ! response=$(curl -sS --max-time 30 -w '\n%{http_code}' "${auth[@]}" "$url" 2>&1)
  then
    pr_target_failure="$(grep -m 1 '^curl:' <<< "$response") ($url)"
    return
  fi
  status=$(tail -n 1 <<< "$response")
  response=$(sed '$d' <<< "$response")
  # A file:// URL, as used in tests, has no HTTP status
  if [[ $status != 200 && $status != 000 ]]
  then
    pr_target_failure="GitHub answered $url with HTTP $status: $(python3 -c 'import json, sys; print(json.load(sys.stdin).get("message", ""))' <<< "$response" 2>/dev/null)"
    test -z "${GITHUB_TOKEN:-}" && pr_target_failure+=" (asked without a GITHUB_TOKEN)"
    return
  fi
  pr_target=$(python3 -c 'import json, sys; print(json.load(sys.stdin)["base"]["ref"])' <<< "$response" 2>/dev/null)
  test -n "$pr_target" || pr_target_failure="the answer from $url has no target branch"
}

# $1 = Name of module
# $2 = Directory of its checkout
# $3 = Remote of the module in that checkout
# $4 = The pull request merge ref checked out, pull/<number>/merge
# Warns if the pull request is merged into an older head of its target branch
# than the current one, which the other modules are cloned at, and notes the
# module in merge-behind.txt for the pipeline to report if the build fails.
function check_merge_base {
  local target
  local assumed=
  local current
  if [[ "$1" == "${OPM_JOB_REPOSITORY:-}" && -n "${OPM_TARGET_BRANCH:-}" ]]
  then
    target=$OPM_TARGET_BRANCH
  else
    lookup_pr_target $1 "$4"
    target=${pr_target:-${OPM_TARGET_BRANCH:-master}}
    if test -n "$pr_target_failure"
    then
      echo "Warning: could not look up the target branch of the $1 pull request: $pr_target_failure" >&2
      assumed=1
    fi
  fi
  current=$(git -C "$2" ls-remote "$3" "refs/heads/$target" | cut -f1)
  if test -z "$current"
  then
    echo "Warning: could not find the head of $1 $target; not checking that the $1 pull request is merged into it" >&2
    return
  fi
  # A merge from GitHub or Jenkins has the head of the target branch as a parent
  git -C "$2" cat-file -p HEAD | sed -n 's/^parent //p' | grep -qx "$current" && return
  # Jenkins does not merge a pull request which already contains it
  if test "$(git -C "$2" rev-parse --is-shallow-repository)" = false
  then
    git -C "$2" fetch -q --no-tags "$3" "refs/heads/$target" &&
      git -C "$2" merge-base --is-ancestor "$current" HEAD && return
  fi
  {
    echo "Warning: the $1 pull request is merged into an older head of $target than the current one, $current."
    echo "The other modules are cloned at their current heads, so the build may fail for reasons that have"
    echo "nothing to do with the pull request. Triggering the build again does not help: push to the pull"
    echo "request branch, or close and reopen the pull request, to have GitHub merge it into the current $target."
    if test -n "$assumed"
    then
      echo "The target branch $target was assumed, as it could not be looked up. If the pull request targets"
      echo "another branch, this warning may be wrong."
    fi
  } >&2
  echo "$1 (${assumed:+assumed }$target)" >> "$WORKSPACE/merge-behind.txt"
}

# $1 = Name of module
# $2 = Additional cmake parameters
# $3 = Build root
# $4 = 1 to run tests
function init_and_build_module {
  mkdir -p $3/build-$1
  pushd $3/build-$1
  test_build=0
  if test -n "$4"
  then
    test_build=$4
  fi
  build_module "$2" $test_build $WORKSPACE/deps/$1
  test $? -eq 0 || exit 1
  popd
}

# Uses pre-filled arrays upstreams, and associativ array upstreamRev
# which holds the revisions to use for upstreams.
function build_upstreams {
  for upstream in ${upstreams[*]}
  do
    echo "Building upstream $upstream=${upstreamRev[$upstream]} configuration=$configuration"
    # Build upstream and execute installation
    init_and_build_module $upstream "-DCMAKE_PREFIX_PATH=$WORKSPACE/$configuration/install -DCMAKE_INSTALL_PREFIX=$WORKSPACE/$configuration/install ${EXTRA_MODULE_FLAGS[$upstream]}" $WORKSPACE/$configuration
    test $? -eq 0 || exit 1
  done
  test $? -eq 0 || exit 1
}

# $1 - name of the module we are called from
# Uses pre-filled arrays downstreams, and associativ array downstreamRev
# which holds the default revisions to use for downstreams
function build_downstreams {
  egrep_cmd="xml_grep --wrap testsuites --cond testsuite $WORKSPACE/$configuration/build-$1/testoutput.xml"
  for downstream in ${downstreams[*]}
  do
    echo "Building downstream $downstream=${downstreamRev[$downstream]} configuration=$configuration"
    # Build downstream and execute installation
    init_and_build_module $downstream "-DCMAKE_PREFIX_PATH=$WORKSPACE/$configuration/install -DCMAKE_INSTALL_PREFIX=$WORKSPACE/$configuration/install -DOPM_TESTS_ROOT=$OPM_TESTS_ROOT ${EXTRA_MODULE_FLAGS[$downstream]}" $WORKSPACE/$configuration 1
    test $? -eq 0 || exit 1

    # Installation for downstream
    pushd .
    cd $WORKSPACE/$configuration/build-$downstream

    if [ ! -z $BUILDTHREADS ]
    then
      cmake --build . --target install -- -j$BUILDTHREADS
    else
      cmake --build . --target install
    fi
    popd
    egrep_cmd="$egrep_cmd $WORKSPACE/$configuration/build-$downstream/testoutput.xml"
  done

  $egrep_cmd > $WORKSPACE/$configuration/testoutput.xml

  # Add testsuite name
  sed -e "s/classname=\"TestSuite\"/classname=\"${configuration}\"/g" -i $WORKSPACE/$configuration/testoutput.xml

  test $? -eq 0 || exit 1
}

# $1 = Name of main module
function clone_repositories {
  if [[ "$sha1" == pull/*/merge ]]
  then
    check_merge_base $1 "$WORKSPACE" origin "$sha1"
  fi

  mkdir -p $WORKSPACE/deps
  for upstream in ${upstreams[*]}
  do
    if test "$upstream" != "opm-common"
    then
      clone_module ${upstream} ${upstreamRev[$upstream]}
    elif [[ "${upstreamRev[$upstream]}" == pull/*/merge ]]
    then
      check_merge_base $upstream "$WORKSPACE/deps/$upstream" origin "${upstreamRev[$upstream]}"
    fi
  done

  if grep -q "with downstreams" <<< $ghprbCommentBody
  then
    for downstream in ${downstreams[*]}
    do
      clone_module ${downstream} ${downstreamRev[$downstream]}
    done
  fi

  ln -sf $WORKSPACE $WORKSPACE/deps/$1
}

# $1 = Name of main module
function build_module_full {
  PY_MAJOR=`python3 --version | awk -F ' ' '{print $2}' | awk -F '.' '{print $1}'`
  PY_MINOR=`python3 --version | awk -F ' ' '{print $2}' | awk -F '.' '{print $2}'`
  for configuration in ${!configurations[@]}
  do
    export PYTHONPATH="$WORKSPACE/$configuration/install/lib/python$PY_MAJOR.$PY_MINOR/site-packages"

    # Build upstream modules
    build_upstreams

    # Build main module
    mkdir -p $WORKSPACE/$configuration/build-$1
    pushd $WORKSPACE/$configuration/build-$1
    echo "Building main module $1=$sha1 configuration=$configuration"
    build_module "-DCMAKE_INSTALL_PREFIX=$WORKSPACE/$configuration/install -DOPM_TESTS_ROOT=$OPM_TESTS_ROOT ${EXTRA_MODULE_FLAGS[$1]}" 1 $WORKSPACE
    test $? -eq 0 || exit 1
    cmake --build . --target install
    test $? -eq 0 || exit 1
    popd

    # If no downstream builds we are done
    if grep -q "with downstreams" <<< $ghprbCommentBody
    then
      build_downstreams $1
      test $? -eq 0 || exit 1
    fi
  done

  # Generate a failure report when opm-simulators was tested.
  # The report is always generated from the 'default' configuration data
  # since that is the configuration we have reference data for.
  # The report is diagnostic only, so its errors do not fail the build.
  if test -d $WORKSPACE/default/build-opm-simulators
  then
    $WORKSPACE/deps/opm-simulators/tests/make_failure_report.sh \
    $WORKSPACE/deps/opm-tests \
    $WORKSPACE/default/build-opm-simulators \
    $WORKSPACE/default/build-opm-simulators || \
      echo "Warning: failure report failed (exit status $?)" >&2
  fi

  if grep -q -i " run " <<< $ghprbCommentBody
  then
    $WORKSPACE/deps/opm-common/jenkins/handle-run-trigger.sh
    test $? -eq 0 || exit 1
  fi

  if grep -q -i "update_data" <<< $ghprbCommentBody
  then
    export configuration=default
    export OPM_TESTS_ROOT=$WORKSPACE/deps/opm-tests
    $WORKSPACE/deps/opm-common/jenkins/update-opm-tests.sh $1
    test $? -eq 0 || exit 1
  fi
}

# Run static analysis checks for a given module
# Assumes coverage_gcov, debug_iterator and clang_lto build configurations
# has been built.
# $1 - Name of main module
function run_static_analysis {
  if test -d $WORKSPACE/coverage_gcov
  then
    pushd $WORKSPACE/coverage_gcov/build-$1
    gcovr -j$TESTTHREADS --xml -r /build -o /build/coverage.xml
    popd
  fi

  if test -d $WORKSPACE/debug_iterator
  then
    pushd $WORKSPACE/debug_iterator/build-$1
    ninja doc
    popd
  fi

  COMPILE_COMMANDS=$WORKSPACE/clang_lto/build-$1/compile_commands.json
  if test -d $WORKSPACE/clang_lto
  then
    pushd $WORKSPACE
    infer run \
          --compilation-database $COMPILE_COMMANDS \
          --keep-going \
          --pmd-xml \
          -j $TESTTHREADS
    popd

    run-clang-tidy -checks='clang-analyzer.*' \
                   -p $WORKSPACE/clang_lto/build-$1/ \
                   -j$TESTTHREADS | tee $WORKSPACE/clang-tidy-report.log

    cppcheck --project=${COMPILE_COMMANDS} \
             -q \
              --force \
              --enable=all \
              --xml \
              --xml-version=2 \
              $CPPCHECK_IGNORE_LIST \
              -j$TESTTHREADS \
              --output-file=$WORKSPACE/cppcheck-result.xml
  fi
}
