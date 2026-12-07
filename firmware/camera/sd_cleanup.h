#pragma once
#include <string>
namespace sdcleanup {
enum class Result { Error, Empty, Removed };
struct Failure { const char *reason="none"; std::string path,child; unsigned depth=0; };
// Iterative descent: fixed call depth even with nested SD folders.
// One deletion per call lets the caller service HTTP between steps.
template<class Store> Result step(Store& store, const std::string& path="/", unsigned depth=0, Failure *failure=nullptr) {
  if (failure) *failure=Failure{};
  std::string current=path;
  auto fail=[&](const char *reason,const std::string& child=std::string()) {
    if (failure) { failure->reason=reason; failure->path=current; failure->child=child; failure->depth=depth; }
    return Result::Error;
  };
  for (;;) {
    if (depth>24) return fail("directory_depth_limit");
    std::string child; bool directory=false;
    int found=store.first(current,child,directory);
    if (found<0) return fail("directory_read_failed");
    if (!found) {
      if (current==path) return Result::Empty;
      return store.removeDir(current) ? Result::Removed : fail("directory_remove_failed");
    }
    const std::string prefix=current=="/" ? "/" : current+"/";
    if (child.size()<=prefix.size() || child.compare(0,prefix.size(),prefix)!=0 ||
        child.substr(prefix.size())=="." || child.substr(prefix.size())==".." ||
        child.find('/',prefix.size())!=std::string::npos) return fail("invalid_child_path",child);
    if (!directory) return store.removeFile(child) ? Result::Removed : fail("file_remove_failed",child);
    current=child; ++depth;
  }
}
}
