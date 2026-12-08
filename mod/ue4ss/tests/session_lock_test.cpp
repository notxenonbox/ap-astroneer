// Native unit tests for the save <-> AP session lock (no UE4SS needed).
// Build & run: g++ -std=c++20 -Imod/ue4ss/src -Imod/ue4ss/third_party mod/ue4ss/tests/session_lock_test.cpp mod/ue4ss/src/session_lock.cpp -o /tmp/session_lock_test && /tmp/session_lock_test
#include "session_lock.hpp"
#include <cassert>
#include <cstdio>
#include <filesystem>
using namespace ap_astroneer;
int main(){
  SessionIdentity A{"seedA","Bob",0}, B{"seedB","Bob",0};
  SessionEndpoint epA{"localhost",38281,"Bob","",false}, epOther{"archipelago.gg",50000,"Bob","",true};
  SaveBinding bA{A,epA,-1,"",false};
  auto ev=[&](const SaveBinding* b,bool nw,bool sc,bool cn,SessionIdentity id,SessionEndpoint ep,bool g){
    SaveEvaluationInput in; in.binding=b; in.is_new_game=nw; in.slot_connected=sc; in.connecting=cn; in.connected_identity=id; in.connected_endpoint=ep; in.grace_elapsed=g; return evaluate_save(in);};
  assert(ev(nullptr,false,false,false,{},{},true)==SaveVerdict::Vanilla);
  assert(ev(nullptr,true,true,false,A,epA,false)==SaveVerdict::BindAsNew);
  assert(ev(nullptr,false,true,false,A,epA,false)==SaveVerdict::WaitForConnection);
  assert(ev(nullptr,false,true,false,A,epA,true)==SaveVerdict::RefusedExistingSave);
  assert(ev(&bA,false,true,false,A,epA,true)==SaveVerdict::Active);
  assert(ev(&bA,false,true,false,B,epA,true)==SaveVerdict::RefusedOtherSession);
  assert(ev(&bA,false,true,false,B,epOther,true)==SaveVerdict::Reconnect);
  assert(ev(&bA,false,false,false,{},{},true)==SaveVerdict::ConnectWithBinding);
  assert(ev(&bA,false,false,true,{},epA,true)==SaveVerdict::WaitForConnection);
  assert(ev(&bA,false,false,true,{},epOther,true)==SaveVerdict::Reconnect);
  assert(ev(&bA,true,true,false,B,epOther,false)==SaveVerdict::BindAsNew);
  // store
  auto p=std::filesystem::temp_directory_path()/"ap_saves_test.json"; std::filesystem::remove(p);
  SaveBindingStore s; assert(s.load(p.string())); assert(s.size()==0);
  s.bind("My Run$2026.12.08-10.00.00",bA); assert(s.find("My Run")); assert(s.find(" My Run "));
  assert(s.set_last_consumable_index("My Run",7)); assert(s.save());
  SaveBindingStore s2; assert(s2.load(p.string())); auto* f=s2.find("My Run"); assert(f && f->last_consumable_index==7 && f->identity.seed_name=="seedA" && f->endpoint.host=="localhost" && !f->endpoint.use_tls);
  assert(s2.rename("My Run$x","Renamed")); assert(!s2.find("My Run") && s2.find("Renamed"));
  assert(s2.duplicate("Renamed","Copy")); assert(s2.find("Copy")->last_consumable_index==7);
  std::puts("session_lock: all tests passed");
}
