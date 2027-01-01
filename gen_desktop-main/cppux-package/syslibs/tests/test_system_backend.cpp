#include "../plugins/system/backend.cpp"

#include <iostream>

namespace {
bool failed(const cppux::abi::value& result){
  return result.is_obj()&&result.get("ok").is_bool()&&!result.get("ok").as_bool();
}

bool require(bool condition,const char* message){
  if(condition) return true;
  std::cerr << message << '\n';
  return false;
}
}

int main(){
  using cppux::abi::value;
  bool ok=true;
  const value info=call("os_info",nullptr,0);
  ok&=require(!failed(info)&&!info.get("platform").as_str().empty(),
              "os_info did not return a platform");

  const value host=call("hostname",nullptr,0);
  ok&=require(host.is_str()&&!host.as_str().empty(),
              "hostname did not return a name");

  const value memory_info=call("memory",nullptr,0);
  ok&=require(!failed(memory_info)&&memory_info.get("total").as_num()>0&&
              memory_info.get("available").as_num()>=0,
              "memory did not return valid totals");

  const value first_cpu=call("cpu_percent",nullptr,0);
  const value second_cpu=call("cpu_percent",nullptr,0);
  ok&=require(first_cpu.is_num()&&second_cpu.is_num()&&
              first_cpu.as_num()>=0&&first_cpu.as_num()<=100&&
              second_cpu.as_num()>=0&&second_cpu.as_num()<=100,
              "cpu_percent returned an invalid sample");

  const value process_list=call("tasks",nullptr,0);
  ok&=require(process_list.is_arr()&&!process_list.as_arr().empty(),
              "tasks did not return running processes");
  const value uptime=call("uptime",nullptr,0);
  ok&=require(uptime.is_num()&&uptime.as_num()>0,
              "uptime did not return a positive duration");
  return ok?0:1;
}
