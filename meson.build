project(
  'x3d-toggle',
  'c',
  version: '2.2.0',
  meson_version: '>=1.0.0'
)

fs = import('fs')

source_root = meson.current_source_dir()
artifact_root = meson.current_build_dir() / 'artifacts'
generated_root = artifact_root / 'build'
binary_root = artifact_root / 'bin'
tests_dir = source_root / 'extras/dev/dev-toolsets/tests'
make = find_program('make')
shell = find_program('sh')
env_program = find_program('env')
test_env = environment()
test_env.set('X3D_BUILD', generated_root)
test_env.set('X3D_BIN', binary_root)

with_dev = get_option('with_dev') ? 'WITH_DEV=1' : 'WITH_DEV=0'

build_stamp = configure_file(
  input: 'Makefile',
  output: 'meson-build-stamp.in',
  copy: true
)

run_make = '''
set -eu
target="$1"
stamp="$2"
shift 2
"$MAKE" -C "$SOURCE_ROOT" "$target" "DIR_BUILD=$BUILD_ROOT" "BIN=$BIN_ROOT" "$@" >/dev/null
mkdir -p "$(dirname "$stamp")"
: > "$stamp"
'''

base_target = custom_target(
  'base',
  output: 'base.stamp',
  input: build_stamp,
  command: [
    env_program, 'MAKE=' + make.full_path(),
    'SOURCE_ROOT=' + source_root,
    'BUILD_ROOT=' + generated_root,
    'BIN_ROOT=' + binary_root,
    shell, '-c', run_make, 'sh',
    'build', '@OUTPUT@', with_dev
  ],
  build_by_default: true,
  build_always_stale: true
)

gtk4 = dependency('gtk4', required: get_option('gtk4'))
adwaita = dependency('libadwaita-1', required: get_option('gtk4'))
if get_option('gtk4').enabled() or (get_option('gtk4').auto() and gtk4.found() and adwaita.found())
  custom_target(
    'gtk4',
    output: 'gtk4.stamp',
    input: build_stamp,
    depends: base_target,
    command: [
      env_program, 'MAKE=' + make.full_path(),
      'SOURCE_ROOT=' + source_root,
      'BUILD_ROOT=' + generated_root,
      'BIN_ROOT=' + binary_root,
      shell, '-c', run_make, 'sh',
      'gtk', '@OUTPUT@', with_dev
    ],
    build_by_default: false,
    build_always_stale: true
  )
endif

cmake = find_program(
  'cmake',
  required: get_option('qt6').enabled() or get_option('kdialog').enabled() or get_option('plasmoid').enabled()
)
qt_core = dependency(
  'Qt6Core',
  required: get_option('qt6').enabled() or get_option('kdialog').enabled() or get_option('plasmoid').enabled()
)
qt_widgets = dependency(
  'Qt6Widgets',
  required: get_option('qt6').enabled()
)
qt_qml = dependency(
  'Qt6Qml',
  required: get_option('plasmoid').enabled()
)

if cmake.found() and (get_option('qt6').enabled() or (get_option('qt6').auto() and qt_core.found() and qt_widgets.found()))
  custom_target(
    'qt6',
    output: 'qt6.stamp',
    input: build_stamp,
    depends: base_target,
    command: [
      env_program, 'MAKE=' + make.full_path(),
      'SOURCE_ROOT=' + source_root,
      'BUILD_ROOT=' + generated_root,
      'BIN_ROOT=' + binary_root,
      shell, '-c', run_make, 'sh',
      'qt6', '@OUTPUT@', with_dev
    ],
    build_by_default: false,
    build_always_stale: true
  )
endif

if cmake.found() and (get_option('kdialog').enabled() or (get_option('kdialog').auto() and qt_core.found()))
  custom_target(
    'kdialog',
    output: 'kdialog.stamp',
    input: build_stamp,
    depends: base_target,
    command: [
      env_program, 'MAKE=' + make.full_path(),
      'SOURCE_ROOT=' + source_root,
      'BUILD_ROOT=' + generated_root,
      'BIN_ROOT=' + binary_root,
      shell, '-c', run_make, 'sh',
      'kdialog', '@OUTPUT@', with_dev
    ],
    build_by_default: false,
    build_always_stale: true
  )
endif

if cmake.found() and (get_option('plasmoid').enabled() or (get_option('plasmoid').auto() and qt_core.found() and qt_qml.found()))
  custom_target(
    'plasmoid',
    output: 'plasmoid.stamp',
    input: build_stamp,
    depends: base_target,
    command: [
      env_program, 'MAKE=' + make.full_path(),
      'SOURCE_ROOT=' + source_root,
      'BUILD_ROOT=' + generated_root,
      'BIN_ROOT=' + binary_root,
      shell, '-c', run_make, 'sh',
      'plasmoid', '@OUTPUT@', with_dev
    ],
    build_by_default: false,
    build_always_stale: true
  )
endif

go = find_program('go', required: get_option('web').enabled())
if go.found() and (get_option('web').enabled() or get_option('web').auto())
  custom_target(
    'web',
    output: 'web.stamp',
    input: build_stamp,
    depends: base_target,
    command: [
      env_program, 'MAKE=' + make.full_path(),
      'SOURCE_ROOT=' + source_root,
      'BUILD_ROOT=' + generated_root,
      'BIN_ROOT=' + binary_root,
      shell, '-c', run_make, 'sh',
      'web', '@OUTPUT@', with_dev
    ],
    build_by_default: false,
    build_always_stale: true
  )
endif

pandoc = find_program('pandoc', required: false)
if pandoc.found()
  custom_target(
    'manpage',
    input: 'docs/x3d-toggle.1.md',
    output: 'x3d-toggle.1',
    command: [pandoc, '-s', '-t', 'man', '@INPUT@', '-o', '@OUTPUT@'],
    build_by_default: true
  )
else
  warning('pandoc not found. The generated man page target is unavailable.')
endif

if fs.is_file(tests_dir / 'common_model_test.c')
  test(
    'common-model',
    make,
    args: [
      '-C', source_root, 'test-common', 'test-ycruncher',
      'DIR_BUILD=' + generated_root,
      'BIN=' + binary_root,
      with_dev
    ],
    env: test_env,
    timeout: 900
  )
endif
if fs.is_file(tests_dir / 'backend_runtime_test.c') and fs.is_file(tests_dir / 'ebpf_detection_test.c')
  test(
    'backend-and-detection',
    make,
    args: [
      '-C', source_root, 'test-backend', 'test-detection',
      'DIR_BUILD=' + generated_root,
      'BIN=' + binary_root,
      with_dev
    ],
    env: test_env,
    timeout: 1200
  )
endif
