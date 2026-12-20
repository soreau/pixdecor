project(
    'pixdecor',
    'c',
    'cpp',
    version: '0.1.0',
    license: 'MIT',
    meson_version: '>=0.59.0',
    default_options: [
        'cpp_std=c++17',
        'c_std=c11',
    ],
)

add_project_arguments(['-DWLR_USE_UNSTABLE'], language: ['cpp', 'c'])
add_project_arguments(['-DWAYFIRE_PLUGIN'], language: ['cpp', 'c'])
add_project_link_arguments(['-rdynamic','-fPIC'], language:'cpp')

wayfire = dependency('wayfire', version: '>=0.11.0')
glm    = dependency('glm')
gtk = dependency('gtk4', version: '>=4.2')
gio_unix = dependency('gio-unix-2.0')

subdir('src')
subdir('metadata')
subdir('locale')
