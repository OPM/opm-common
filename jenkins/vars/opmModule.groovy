// Builds an OPM module in a multibranch pipeline, one parallel stage per
// build configuration. Each stage runs the module's jenkins/build.sh in the
// OPM CI docker image, with the environment the old pull request builder
// jobs provided.
//
// The build configurations are selected from the trigger comment by
// build-configurations.sh in the image. Trigger keywords which need the
// build of a particular configuration are only passed to the stage
// building it, and fail the build if that configuration is not built.
// update_data and run (norne and norne_parallel) need default. The wheels
// trigger adds a stage of its own, which only needs the sources.
//
// Arguments (all optional):
//   module         - name of the module (default: the repository name)
//   buildModule    - build this OPM module instead of the job's repository,
//                    e.g. 'opm-simulators' for opm-tests. It is checked out
//                    at master, or at the pull request given by
//                    '<buildModule>=<number>' in the comment, and a pull
//                    request of the job's repository is passed on as
//                    '<repository>=<number>'
//   image          - docker image to build in (default: env.OPM_CI_DOCKER)
//   dockerArgs     - additional docker run arguments, e.g. volumes
//   hostScripts    - directory with the wheels scripts on the builder
//                    (default '/var/lib/jenkins/build-scripts')
//   downstreams    - build downstreams unless the comment says
//                    'no downstreams' (default true)
//   label          - agent label to run the configurations on
//   statusContexts - report a commit status per configuration
//                    (default true, requires pipeline-githubnotify-step)
//   branchTriggers - map of branch name to the trigger comment to use for
//                    builds of that branch
//   keepWorkspace  - keep the workspaces after the build, e.g. for debugging
//                    (default false)
//   nvccParser     - id of a Groovy based warnings parser for nvcc,
//                    defined in the Jenkins configuration
//   notifyBranches - branches whose failed or unstable builds are emailed to
//                    the authors of the changes and Jenkins' default
//                    recipients (default ['master'], requires email-ext)
def call(Map args = [:]) {
  String repository = repositoryName()
  Map opts = [module: args.buildModule ?: args.module ?: repository,
              repository: repository,
              buildModule: args.buildModule,
              image: args.image ?: env.OPM_CI_DOCKER,
              dockerArgs: args.dockerArgs ?: '--shm-size=2048m --cap-add=SYS_PTRACE ' +
                                              '-v /var/lib/jenkins/.ccache-docker:/ccache ' +
                                              '-v /var/lib/jenkins/opm-tests-updater/workspace/opm-tests:/opm-tests ' +
                                              '-v /var/lib/jenkins/.ssh:/home/ubuntu/.ssh:ro',
              hostScripts: args.hostScripts ?: '/var/lib/jenkins/build-scripts',
              statusContexts: args.containsKey('statusContexts') ? args.statusContexts : true,
              keepWorkspace: args.keepWorkspace ?: false,
              nvccParser: args.nvccParser]
  String label = args.label
  if (!opts.image)
    error 'No docker image given, set OPM_CI_DOCKER or pass image'

  try {
    buildAll(args, opts, label)
  } catch (err) {
    currentBuild.result = err instanceof org.jenkinsci.plugins.workflow.steps.FlowInterruptedException ?
                          'ABORTED' : 'FAILURE'
    throw err
  } finally {
    notifyFailure(args.notifyBranches ?: ['master'])
  }
}


def buildAll(Map args, Map opts, String label) {
  String comment = opmTriggerComment()
  if (comment)
    echo "Triggered by comment: ${comment}"
  else if (!env.CHANGE_ID && args.branchTriggers?.get(env.BRANCH_NAME)) {
    comment = args.branchTriggers[env.BRANCH_NAME]
    echo "Using trigger for branch ${env.BRANCH_NAME}: ${comment}"
  }
  if (opts.buildModule) {
    // The revision of the module comes from the comment, the pull request
    // of the job's repository is passed on to the module's build
    Map revision = moduleRevision(comment, opts.buildModule)
    opts.sha1 = revision.sha1
    comment = revision.comment
    if (env.CHANGE_ID)
      comment += " ${opts.repository}=${env.CHANGE_ID}"
    echo "Building ${opts.buildModule} ${opts.sha1}"
  } else
    opts.sha1 = env.CHANGE_ID ? "pull/${env.CHANGE_ID}/merge" : env.BRANCH_NAME
  opts.targetBranch = env.CHANGE_TARGET ?: ''
  boolean downstreams = args.containsKey('downstreams') ? args.downstreams : true
  comment = addDownstreams(comment, downstreams)

  // The configurations depend on the trigger comment
  List names
  node(label) {
    withEnv(["ghprbCommentBody=${comment}", "OPM_IMAGE=${opts.image}"]) {
      names = sh(returnStdout: true,
                 script: 'docker run --rm -e ghprbCommentBody --entrypoint /bin/bash "$OPM_IMAGE" ' +
                         '-c \'source $TOOLCHAIN_DIR/build-configurations.sh; echo $BTYPES\'').trim().tokenize()
    }
  }
  if (!names)
    error 'No build configurations selected'

  Map route = routeTriggers(comment, names)
  if (route.error)
    error route.error
  opts.updateData = route.updateData
  if (route.updateData || route.run)
    echo "Triggers for the default configuration: update_data=${route.updateData}, run=${route.run}"

  def branches = [:]
  for (int i = 0; i < names.size(); ++i) {
    String name = names[i]
    String stageComment = commentForConfig(comment, name)
    branches[name] = {
      node(label) {
        stage(name) {
          buildConfig(name, stageComment, opts)
        }
      }
    }
  }
  if (route.wheels) {
    branches.wheels = {
      node(label) {
        stage('wheels') {
          buildWheels(comment, opts)
        }
      }
    }
  }

  parallel branches
}


def buildConfig(String name, String comment, Map opts) {
  String context = "jenkins/${name}"
  if (opts.statusContexts)
    githubNotify context: context, status: 'PENDING', description: 'Building'

  boolean failed = false
  try {
    deleteDir()
    checkoutModule(opts)

    // Select the toolchain and build type belonging to this configuration.
    // This runs in the container, replacing its entry point. The name is
    // not passed as BTYPE, as build-configurations.sh uses that variable.
    writeFile file: '.jenkins-build-config.sh', text: '''#!/bin/bash
source $TOOLCHAIN_DIR/build-configurations.sh
types=($BTYPES)
toolchains=($CMAKE_TOOLCHAIN_FILES)
buildconfigs=($BUILD_CONFIGS)
for i in ${!types[@]}
do
  if [ "${types[$i]}" = "$OPM_CONFIGURATION" ]
  then
    export BTYPES=$OPM_CONFIGURATION
    export CMAKE_TOOLCHAIN_FILES=${toolchains[$i]}
    export BUILD_CONFIGS=${buildconfigs[$i]}
    exec /build/jenkins/build.sh
  fi
done
echo "Configuration $OPM_CONFIGURATION not found in $TOOLCHAIN_DIR/build-configurations.sh"
exit 1
'''

    withEnv(["sha1=${opts.sha1}",
             "ghprbCommentBody=${comment}",
             "OPM_CONFIGURATION=${name}",
             "OPM_JOB_REPOSITORY=${opts.repository}",
             "OPM_TARGET_BRANCH=${opts.targetBranch}",
             "OPM_IMAGE=${opts.image}"]) {
      // The output is also kept in a log of its own for the warnings parsers,
      // as the console log mixes the parallel configurations
      sh "#!/bin/bash\nset -o pipefail\n" +
         "docker run ${opts.dockerArgs} --rm -u \$(id -u) -v \"\$WORKSPACE\":/build " +
         '-e sha1 -e ghprbCommentBody -e OPM_CONFIGURATION -e OPM_JOB_REPOSITORY -e OPM_TARGET_BRANCH -e GITHUB_TOKEN ' +
         '--entrypoint /bin/bash "$OPM_IMAGE" /build/.jenkins-build-config.sh ' +
         "2>&1 | tee build-${name}.log"

      // Steps on the builder which need the default configuration
      if (name == 'default' && opts.updateData)
        sh "rm -f deps/${opts.module} && ln -sf \"\$WORKSPACE\" deps/${opts.module} && " +
           "deps/opm-common/jenkins/open-data-update-pr.sh ${opts.repository}"
    }
  } catch (err) {
    failed = true
    if (opts.statusContexts)
      githubNotify context: context, status: 'FAILURE', description: withMergeBehind('Build failed')
    throw err
  } finally {
    // Ensure the test report is collected even if a downstream fails to build.
    // Each tested module has its own report, the parallel stages keep the
    // configurations apart.
    def results = junit testResults: "${name}/build-*/testoutput.xml", allowEmptyResults: true
    if (opts.statusContexts && !failed) {
      if (results.failCount > 0)
        githubNotify context: context, status: 'FAILURE',
                     description: withMergeBehind("${results.failCount} of ${results.totalCount} tests failed")
      else
        githubNotify context: context, status: 'SUCCESS',
                     description: "${results.totalCount} tests passed"
    }
    String behind = mergeBehind()
    if (behind && (failed || results.failCount > 0))
      echo "Warning: the pull request merge is behind its target branch for ${behind}, which may have " +
           "caused the failure; see the warning at the start of build-${name}.log. Push to the pull " +
           'request branch, or close and reopen it, to have GitHub update the merge.'

    recordWarnings(name, opts.nvccParser)

    // Produced only when tests fail or by the update_data and run triggers
    archiveArtifacts artifacts: "data_diff, ${name}/build-opm-simulators/failure_report/*.pdf, " +
                                'deps/opm-tests/norne/norne-wells*.pdf',
                     allowEmptyArchive: true

    // The build trees of the module and all downstreams are large
    if (!opts.keepWorkspace)
      deleteDir()
  }
}


// Builds and tests the Python wheels. They are built from the revisions on
// GitHub in a docker build of their own, and only need the sources of the
// modules: the build scripts in opm-simulators and the Python tests.
def buildWheels(String comment, Map opts) {
  String context = 'jenkins/wheels'
  if (opts.statusContexts)
    githubNotify context: context, status: 'PENDING', description: 'Building the wheels'

  try {
    deleteDir()
    checkoutModule(opts)

    // Clone the dependencies in the image like a build does, by running the
    // module's build script up to and including the clone
    writeFile file: '.jenkins-clone.sh', text: '''#!/bin/bash
exec bash -c "$(sed '/^clone_repositories/q' /build/jenkins/build.sh)" /build/jenkins/build.sh
'''

    // The wheels are tested with opm-simulators, also for opm-common
    withEnv(["sha1=${opts.sha1}",
             "ghprbCommentBody=${comment} with downstreams",
             "OPM_JOB_REPOSITORY=${opts.repository}",
             "OPM_TARGET_BRANCH=${opts.targetBranch}",
             "OPM_IMAGE=${opts.image}"]) {
      sh "docker run ${opts.dockerArgs} --rm -u \$(id -u) -v \"\$WORKSPACE\":/build " +
         '-e sha1 -e ghprbCommentBody -e OPM_JOB_REPOSITORY -e OPM_TARGET_BRANCH -e GITHUB_TOKEN ' +
         '--entrypoint /bin/bash "$OPM_IMAGE" /build/.jenkins-clone.sh'
      try {
        sh "${opts.hostScripts}/build-pypi-pr.sh ${opts.module}"
        sh "${opts.hostScripts}/test-pypi-wheels.sh \"\$WORKSPACE/deps/opm-simulators\" \"\$WORKSPACE\""
      } finally {
        // Also kept when the tests fail, for testing them by hand
        archiveArtifacts artifacts: 'deps/opm-simulators/python/docker/wheelhouse/*.whl',
                         allowEmptyArchive: true
        sh 'docker system prune -f'
      }
    }
    if (opts.statusContexts)
      githubNotify context: context, status: 'SUCCESS', description: 'The wheels were built and tested'
  } catch (err) {
    if (opts.statusContexts)
      githubNotify context: context, status: 'FAILURE', description: 'Building or testing the wheels failed'
    throw err
  } finally {
    if (!opts.keepWorkspace)
      deleteDir()
  }
}


// Checks out the job's repository, or the module to build instead of it
def checkoutModule(Map opts) {
  if (!opts.buildModule) {
    checkout scm
    return
  }
  withEnv(["OPM_MODULE=${opts.buildModule}", "OPM_REVISION=${opts.sha1}"]) {
    sh '''git init -q .
git remote add origin "https://github.com/OPM/$OPM_MODULE"
git fetch --depth 1 origin "$OPM_REVISION"
git checkout -q FETCH_HEAD
git log -1 --oneline'''
  }
}


// The modules whose pull request is merged into an older head of its target
// branch, as noted by build-opm-module.sh
String mergeBehind() {
  return fileExists('merge-behind.txt') ? readFile('merge-behind.txt').trim().tokenize('\n').join(', ') : ''
}


// A failure description which notes a merge behind its target branch,
// within the 140 characters GitHub accepts
String withMergeBehind(String description) {
  String behind = mergeBehind()
  if (!behind)
    return description
  String full = "${description}; merge behind for ${behind}: push or reopen the PR"
  return full.length() <= 140 ? full : full.take(137) + '...'
}


// Records compiler and cmake warnings from the build log of a configuration.
// The paths in the container are mapped to the workspace first.
// Requires the Warnings Next Generation plugin.
def recordWarnings(String name, String nvccParser) {
  String log = "build-${name}.log"
  sh "test -f ${log} && sed -i \"s#/build/#\$WORKSPACE/#g\" ${log}; true"
  // gcc and clang warnings look the same, use the parser of the compiler used
  boolean isClang = sh(returnStatus: true,
                       script: "grep -q 'CXX compiler identification is Clang' ${log}") == 0
  List tools = [isClang ? clang(pattern: log) : gcc(pattern: log),
                cmake(pattern: log)]
  if (nvccParser)
    tools << groovyScript(parserId: nvccParser, pattern: log)
  recordIssues id: "warnings-${name}", name: "Warnings (${name})",
               aggregatingResults: true, enabledForFailure: true,
               skipPublishingChecks: true, tools: tools
}


// Emails failed and unstable builds of the given branches to the authors of
// the changes since the last successful build, and to the default recipients
// of the Extended E-mail Notification configuration
def notifyFailure(List branches) {
  String result = currentBuild.currentResult
  if (env.CHANGE_ID || !branches.contains(env.BRANCH_NAME) || !['FAILURE', 'UNSTABLE'].contains(result))
    return
  emailext to: '$DEFAULT_RECIPIENTS',
           recipientProviders: [culprits()],
           subject: "${env.JOB_NAME} #${env.BUILD_NUMBER}: ${result}",
           body: "${env.JOB_NAME} #${env.BUILD_NUMBER} on ${env.BRANCH_NAME}: ${result}\n\n${env.BUILD_URL}"
}


// Downstreams are built unless the comment says otherwise,
// and always for run triggers
@NonCPS
String addDownstreams(String comment, boolean downstreams) {
  String result = comment ?: ''
  if (downstreams && !result.contains('no downstreams'))
    result += ' with downstreams'
  if ((result =~ /(?i) run /).find())
    result += ' with downstreams'
  return result
}


// Decides which configurations the configuration specific triggers run in.
// Mirrors handle-run-trigger.sh and update-opm-tests.sh.
@NonCPS
Map routeTriggers(String comment, List names) {
  Map route = [updateData: (comment =~ /(?i)update_data/).find(),
               wheels: (comment =~ /(?i)wheels/).find(),
               run: (comment =~ /(?i) run /).find(),
               error: null]
  if ((route.updateData || route.run) && !names.contains('default'))
    route.error = 'update_data and run need the default configuration'
  return route
}


// Removes the configuration specific triggers from the other configurations
@NonCPS
String commentForConfig(String comment, String name) {
  if (name == 'default')
    return comment
  return comment.replaceAll(/(?i)update_data/, '').replaceAll(/(?i) run /, ' ')
}


// The revision of a module given as '<module>=<pull request>' in the
// comment, and the comment without it
@NonCPS
Map moduleRevision(String comment, String module) {
  def match = comment =~ /(^|\s)${module}=([0-9]+)/
  if (!match.find())
    return [sha1: 'master', comment: comment]
  return [sha1: "pull/${match.group(2)}/merge",
          comment: comment.replaceFirst(/(^|\s)${module}=[0-9]+/, ' ')]
}


// The name of the repository the multibranch job builds
String repositoryName() {
  String url = scm.userRemoteConfigs[0].url
  return url.tokenize('/:')[-1] - ~/\.git$/
}
