import os
import re

from conan import ConanFile
from conan.tools.build import check_min_cppstd
from conan.tools.files import copy, load


class VettedConan(ConanFile):
    name = "vetted-hpp"
    description = "Validate once, trust the type. Single-header C++20 refinement types."
    license = "MIT"
    url = "https://github.com/aedrax/vetted.hpp"
    homepage = url
    topics = ("validation", "refinement-types", "header-only")
    package_type = "header-library"
    settings = "os", "arch", "compiler", "build_type"
    exports_sources = "include/*", "LICENSE"
    no_copy_source = True

    def set_version(self):
        cmake = load(self, os.path.join(self.recipe_folder, "CMakeLists.txt"))
        self.version = re.search(r"project\(vetted VERSION ([0-9.]+)", cmake).group(1)

    def validate(self):
        check_min_cppstd(self, 20)

    def package(self):
        copy(self, "vetted.hpp", os.path.join(self.source_folder, "include"), os.path.join(self.package_folder, "include"))
        copy(self, "LICENSE", self.source_folder, os.path.join(self.package_folder, "licenses"))

    def package_id(self):
        self.info.clear()   # one package for every compiler and system

    def package_info(self):
        self.cpp_info.set_property("cmake_file_name", "vetted")
        self.cpp_info.set_property("cmake_target_name", "vetted::vetted")
        self.cpp_info.bindirs = []
        self.cpp_info.libdirs = []
