#pragma once
#include <jank/runtime/obj/deferred_cpp_function.hpp>
#include <jank/runtime/rtti.hpp>

namespace planet
{
  // jank compiles a function when it is first called, which can take 0.2 s. This
  // compiles it now, without calling it.
  inline void ready(jank::runtime::object_ref const f)
  {
    if(f.get_type() == jank::runtime::object_type::deferred_cpp_function)
      jank::runtime::expect_object<jank::runtime::obj::deferred_cpp_function>(f)->realize();
  }
}
