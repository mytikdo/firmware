#include <FlipDoDisplayState.hpp>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace flipdo;
int main(){try{
  int checks=0;
  auto check=[&](bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);};
  DisplayState view;
  check(view.update(true,76)==DisplayScreen::Success,"completed tasks show success");
  for(size_t i=0;i<5;++i)check(view.button(i,false)==DisplayAction::Ignore,"hidden tasks cannot be checked");
  check(view.button(5,true)==DisplayAction::Ignore,"long bottom does not undo hidden task");
  check(view.button(5,false)==DisplayAction::ReturnToList,"bottom short returns to list");
  check(view.update(true,76)==DisplayScreen::List,"dismissed success stays dismissed");
  check(view.button(5,false)==DisplayAction::Task,"list button passes to engine");
  check(view.button(6,false)==DisplayAction::Ignore,"invalid row ignored");
  view.update(false,76);check(view.update(true,76)==DisplayScreen::Success,"new completion re-arms success");
  check(view.update(true,5)==DisplayScreen::Charge,"battery priority over success at threshold");
  for(size_t i=0;i<6;++i)for(bool longPress:{false,true})check(view.button(i,longPress)==DisplayAction::Ignore,"charge screen blocks task actions");
  check(view.update(true,7)==DisplayScreen::Charge,"hysteresis holds");
  for(float value:{-1.0f,101.0f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()})
    check(view.update(true,value)==DisplayScreen::Charge,"unknown invalid reading cannot release charge screen");
  check(view.update(false,9.9f)==DisplayScreen::Charge,"below resume stays blocked");
  check(view.update(false,10)==DisplayScreen::List,"resume at boundary");
  check(view.update(false,0)==DisplayScreen::Charge,"zero is critically empty");
  check(view.update(false,100)==DisplayScreen::List,"full recovery");
  DisplayState restored(true);
  check(restored.update(false)==DisplayScreen::Charge&&restored.chargeRequired(),"restored charging latch survives unknown startup sample");
  check(restored.update(false,15)==DisplayScreen::List&&!restored.chargeRequired(),"restored latch clears with sufficient measurement");
  DisplayState usbPrototype;
  check(usbPrototype.update(false)==DisplayScreen::List,"unknown battery alone not fabricated low");
  check(usbPrototype.update(true,-1,false)==DisplayScreen::List,"celebration optional");
  check(usbPrototype.update(true,5.1f)==DisplayScreen::Success,"above critical boundary no latch on first reading");
  std::cout<<checks<<" display policy checks passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
