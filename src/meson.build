# LunaDash's libraries, one static library per module, each with a dependency object that
# carries what its users need (lunadash_<module>_dep). Domains build in dependency order:
# core, then config, then the compositor. Programs are defined in the top-level
# meson.build.
src_include = include_directories('.')

subdir('core')
subdir('config')
subdir('compositor')
