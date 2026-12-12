//tstbtree.cc  
//Author: Chicana D�az, Johan Pier
//Bachelor in Engineering of System
//#include <iostream.h>
#include <iostream>
#include <time.h>
#include <stdlib.h>

#include "BTree.h"
#include <string>

//const std::string keys="CDAMPIWNBKEHOLJYQZFXVRTSGU";
const std::string keys1 = "D1XJ2xTg8zKL9AhijOPQcEowRSp0NbW567BUfCqrs4FdtYZakHIuvGV3eMylmn";
const std::string keys2 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
const std::string keys3 = "DYZakHIUwxVJ203ejOP9Qc8AdtuEop1XvTRghSNbW567BfiCqrs4FGMyzKLlmn";

// convertir main DemoBTree
const Index BTreeSize = 3;
int main ()
{
       bool result;
       Index i;
       BTree <std::string::value_type> bt (BTreeSize);
       for (i = 0; keys1[i]; i++)
       {
               //cout<<"Inserting "<<keys1[i]<<endl;
               result = bt.Insert(keys1[i], i*i);
               //bt.Print(cout);
       }
       bt.Print(cout);
       /*for (i = 0; keys2[i]; i++)
       {
               cout << "Searching " << keys2[i] << " ";
               Ref ObjID = bt.Search(keys2[i]);
               if( ObjID != -1 )
                       cout << "Achei " << keys2[i] << " ID = " << ObjID << endl;
               else
                       cout <<"Nao achei!" << keys2[i] << endl;
       }*/
       /*cout.flush();

       for (i = 0; keys3[i]; i++)
       {
               cout << "Removing " << keys3[i] << " ";
               if( bt.Remove(keys3[i], -1) )
                       cout << keys3[i] << " removido !" << endl;
               else
                       cout <<"Nao achei!" << keys3[i] << endl;
               bt.Print(cout);
       }
       bt.Print(cout);
       cout.flush();*/
       return 1;
}









/*const std::string keys="CDAMPIWNBKEHOLJYQZFXVRTSGU";
const std::string keys2="CDAMPIWNBKEHOLJYQZFXVRTSGU";
const Index BTreeSize = 3;
int main ()
{
       //TXX li;
       BTree <TXX> bt (BTreeSize);
       for (Index i = 0; i < 1000000; i++)
       {
               //cout<<"Inserting "<<keys[i]<<endl;
               bt.Insert(i, i-1);
               //bt.Print(cout);
       }

       for (i = 0; i < 1000; i++)
       {
               TXX key = 975000+(::rand()%50000);
               //cout << "Searching " << (Ref)key << " ";
               Ref ObjID = bt.Search(key);
               if( ObjID != -1 )
                       cout << "Achei " << (Ref)key << " ID = " << ObjID << endl;
               else
                       cout <<"  Nao achei!" << (Ref)key << endl;
       }
       cout.flush();

       return 1;
}*/



/*const Index BTreeSize = 3;
int main ()
{
       bool result;
       Index i;
       BTree <TXX> bt(BTreeSize);
       result = bt.Create ("ernesto3-string-btree-start.dat",ios::in|ios::out);
       if (!result) { cout<<"Please delete testbt.dat"<<endl;return 0; }
       srand( static_cast<size_t>(time( NULL )) );
       LARGE_INTEGER key;
       for (i = 0; i < 1000000; i++)
       {
               //cout<<"Inserting "<<keys[i]<<endl;
               std::string strTmp;
               key.LowPart = rand();
               key.HighPart = rand();
               std::string str(strTmp);
               result = bt.Insert(key.QuadPart, i);
               //bt.Print(cout);
               if( i % 100000 == 0 )
               {       cout << i << endl; cout.flush();        }
       }
       //cout << "Searching D " << bt.Search();
       //bt.Search(1,1);
       cout.flush();
       return 1;
}*/
